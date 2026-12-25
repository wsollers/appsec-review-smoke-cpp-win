#include "matchmaking.hpp"
#include "media.hpp"

#include <cctype>
#include <cstdlib>
#include <ctime>
#include <iomanip>
#include <openssl/crypto.h>
#include <openssl/evp.h>
#include <openssl/hmac.h>
#include <regex>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

using camera::json;
using camera::Problem;
using httplib::Request;
using httplib::Response;

namespace {

void apply_timeouts(httplib::Client& client) {
    client.set_connection_timeout(2);
    client.set_read_timeout(10);
    client.set_write_timeout(10);
}

std::string storage_host() {
    const char* host = std::getenv("CAMERA_STORAGE_HOST");
    return (host && *host) ? std::string(host) : std::string("storage");
}

int storage_port() {
    const char* port = std::getenv("CAMERA_STORAGE_PORT");
    return (port && *port) ? std::atoi(port) : 8090;
}

std::string ticket_hmac_key() {
    const char* key = std::getenv("STUDIO_TICKET_HMAC_KEY");
    return (key && *key) ? std::string(key) : std::string("studio-udp-session-ticket-key-2026");
}

std::string webhook_secret() {
    const char* secret = std::getenv("STUDIO_WEBHOOK_SECRET");
    return (secret && *secret) ? std::string(secret)
                               : std::string("studio-partner-webhook-secret-2026");
}

std::string optional_subject(const Request& req, const camera::SubjectResolver& require_subject) {
    if (!req.has_header("Authorization")) return "anonymous";
    return require_subject(req);
}

std::string url_encode(const std::string& value) {
    std::ostringstream out;
    out << std::hex << std::uppercase;
    for (unsigned char c : value) {
        if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') {
            out << static_cast<char>(c);
        } else {
            out << '%' << std::setw(2) << std::setfill('0') << static_cast<int>(c);
        }
    }
    return out.str();
}

std::string with_query(const std::string& base_path, const httplib::Params& params) {
    if (params.empty()) return base_path;
    std::string out = base_path + "?";
    bool first = true;
    for (const auto& kv : params) {
        if (!first) out += "&";
        first = false;
        out += url_encode(kv.first) + "=" + url_encode(kv.second);
    }
    return out;
}

json parse_json_body(const Request& req) {
    if (req.get_header_value_count("Content-Type") != 1)
        throw Problem(415, "expected application/json");
    const auto ct = req.get_header_value("Content-Type");
    if (ct != "application/json" && ct.rfind("application/json;", 0) != 0)
        throw Problem(415, "expected application/json");
    try {
        return json::parse(req.body);
    } catch (const json::parse_error&) {
        throw Problem(400, "invalid json payload");
    }
}

void relay_reply(const httplib::Result& reply, Response& res, const char* missing_msg) {
    if (!reply || reply->status >= 500) throw Problem(503, "storage service unavailable");
    if (reply->status == 404) throw Problem(404, missing_msg);
    if (reply->status == 400 || reply->status == 422) {
        std::string msg = "invalid request payload";
        try {
            auto err = json::parse(reply->body);
            if (err.is_object() && err.contains("error") && err["error"].is_string()) {
                msg = err["error"].get<std::string>();
            }
        } catch (const std::exception&) {}
        throw Problem(reply->status, msg.c_str());
    }
    if (reply->status >= 400) throw Problem(502, "storage rejected request");
    res.status = reply->status;
    if (reply->status != 204) {
        const auto ct = reply->get_header_value("Content-Type");
        res.set_content(reply->body, ct.empty() ? "application/json" : ct.c_str());
    }
}

void forward_get(const std::string& subject, const std::string& backend_path,
                 Response& res, const char* missing_msg) {
    httplib::Headers headers{{"X-Subject", subject}};
    httplib::Client store(storage_host(), storage_port());
    apply_timeouts(store);
    relay_reply(store.Get(backend_path, headers), res, missing_msg);
}

std::string base64url_encode(const std::string& input) {
    static constexpr char kAlphabet[] =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
    const auto* bytes = reinterpret_cast<const unsigned char*>(input.data());
    const size_t len = input.size();
    std::string out;
    out.reserve(((len + 2) / 3) * 4);

    size_t i = 0;
    while (i + 3 <= len) {
        const uint32_t v = (static_cast<uint32_t>(bytes[i]) << 16) |
                           (static_cast<uint32_t>(bytes[i + 1]) << 8) |
                           static_cast<uint32_t>(bytes[i + 2]);
        out.push_back(kAlphabet[(v >> 18) & 0x3Fu]);
        out.push_back(kAlphabet[(v >> 12) & 0x3Fu]);
        out.push_back(kAlphabet[(v >> 6) & 0x3Fu]);
        out.push_back(kAlphabet[v & 0x3Fu]);
        i += 3;
    }

    const size_t rem = len - i;
    if (rem == 1) {
        const uint32_t v = static_cast<uint32_t>(bytes[i]) << 16;
        out.push_back(kAlphabet[(v >> 18) & 0x3Fu]);
        out.push_back(kAlphabet[(v >> 12) & 0x3Fu]);
    } else if (rem == 2) {
        const uint32_t v = (static_cast<uint32_t>(bytes[i]) << 16) |
                           (static_cast<uint32_t>(bytes[i + 1]) << 8);
        out.push_back(kAlphabet[(v >> 18) & 0x3Fu]);
        out.push_back(kAlphabet[(v >> 12) & 0x3Fu]);
        out.push_back(kAlphabet[(v >> 6) & 0x3Fu]);
    }
    return out;
}

std::string hex_encode(const unsigned char* data, size_t len) {
    static constexpr char kHex[] = "0123456789abcdef";
    std::string out;
    out.reserve(len * 2);
    for (size_t i = 0; i < len; ++i) {
        out.push_back(kHex[(data[i] >> 4) & 0x0Fu]);
        out.push_back(kHex[data[i] & 0x0Fu]);
    }
    return out;
}

bool hex_nibble(char c, uint8_t& out) {
    if (c >= '0' && c <= '9') {
        out = static_cast<uint8_t>(c - '0');
        return true;
    }
    if (c >= 'a' && c <= 'f') {
        out = static_cast<uint8_t>(10 + (c - 'a'));
        return true;
    }
    if (c >= 'A' && c <= 'F') {
        out = static_cast<uint8_t>(10 + (c - 'A'));
        return true;
    }
    return false;
}

bool hex_decode(const std::string& hex, std::vector<uint8_t>& out) {
    if ((hex.size() % 2) != 0) {
        return false;
    }
    out.clear();
    out.reserve(hex.size() / 2);
    for (size_t i = 0; i < hex.size(); i += 2) {
        uint8_t hi = 0;
        uint8_t lo = 0;
        if (!hex_nibble(hex[i], hi) || !hex_nibble(hex[i + 1], lo)) {
            return false;
        }
        out.push_back(static_cast<uint8_t>((hi << 4) | lo));
    }
    return true;
}

bool parse_strict_epoch(const std::string& text, int64_t& ts) {
    if (text.empty() || text.size() > 15) {
        return false;
    }
    int64_t value = 0;
    for (unsigned char c : text) {
        if (!std::isdigit(c)) {
            return false;
        }
        value = value * 10 + static_cast<int64_t>(c - '0');
    }
    ts = value;
    return true;
}

bool is_supported_partner(const std::string& partner) {
    return partner == "twitch_drops" || partner == "xbox_store" || partner == "discord_mod";
}

} // namespace

namespace camera {

std::string mint_session_ticket(const std::string& owner,
                                const std::string& region,
                                const std::string& playlist,
                                int64_t expires_at,
                                const std::string& hmac_key) {
    if (region != "us-east" && region != "us-west" && region != "eu-west") {
        throw Problem(400, "unsupported matchmaking region");
    }
    static const std::regex playlist_re("^[A-Za-z0-9_:|=-]{1,48}$");
    if (!std::regex_match(playlist, playlist_re)) {
        throw Problem(400, "invalid playlist identifier");
    }

    const std::string canonical =
        "v=1|sub=" + owner + "|role=player|region=" + region +
        "|playlist=" + playlist + "|exp=" + std::to_string(expires_at);
    const std::string payload_b64u = base64url_encode(canonical);

    unsigned char mac[EVP_MAX_MD_SIZE];
    unsigned int mac_len = 0;
    if (!HMAC(EVP_sha256(),
              hmac_key.data(),
              static_cast<int>(hmac_key.size()),
              reinterpret_cast<const unsigned char*>(payload_b64u.data()),
              payload_b64u.size(),
              mac,
              &mac_len) ||
        mac_len != 32) {
        throw std::runtime_error("failed to compute session ticket mac");
    }

    return payload_b64u + "." + hex_encode(mac, 32);
}

bool verify_partner_webhook(const std::string& timestamp_header,
                            const std::string& raw_body,
                            const std::string& signature_header,
                            const std::string& secret,
                            int64_t now_epoch) {
    int64_t ts = 0;
    if (!parse_strict_epoch(timestamp_header, ts) || std::llabs(now_epoch - ts) > 300) {
        return false;
    }
    if (signature_header.rfind("sha256=", 0) != 0) {
        return false;
    }

    std::vector<uint8_t> provided_sig;
    if (!hex_decode(signature_header.substr(7), provided_sig)) {
        return false;
    }
    if (provided_sig.empty() || provided_sig.size() > 32) {
        return false;
    }

    const std::string signed_payload = timestamp_header + "." + raw_body;
    unsigned char expected_mac[EVP_MAX_MD_SIZE];
    unsigned int mac_len = 0;
    if (!HMAC(EVP_sha256(),
              secret.data(),
              static_cast<int>(secret.size()),
              reinterpret_cast<const unsigned char*>(signed_payload.data()),
              signed_payload.size(),
              expected_mac,
              &mac_len) ||
        mac_len != 32) {
        return false;
    }

    return CRYPTO_memcmp(expected_mac, provided_sig.data(), provided_sig.size()) == 0;
}

void register_matchmaking_routes(httplib::Server& server, SubjectResolver require_subject) {
    server.Post("/api/matchmaking/ticket", [require_subject](const Request& req, Response& res) {
        auto owner = require_subject(req);
        json body = parse_json_body(req);
        if (!body.is_object() ||
            !body.contains("playlist") || !body["playlist"].is_string() ||
            !body.contains("region") || !body["region"].is_string()) {
            throw Problem(400, "playlist and region are required");
        }

        const std::string playlist = body["playlist"].get<std::string>();
        const std::string region = body["region"].get<std::string>();
        const int64_t expires_at = static_cast<int64_t>(std::time(nullptr)) + 600;
        const std::string token =
            mint_session_ticket(owner, region, playlist, expires_at, ticket_hmac_key());

        json store_payload{
            {"region", region},
            {"playlist", playlist},
            {"role", "player"},
            {"expires_at", expires_at},
            {"ticket_token", token},
        };

        httplib::Headers headers{{"X-Subject", owner}};
        httplib::Client store(storage_host(), storage_port());
        apply_timeouts(store);
        relay_reply(store.Post("/matchmaking/tickets", headers, store_payload.dump(), "application/json"),
                    res, "matchmaking endpoint not found");
    });

    server.Get(R"(/api/matchmaking/ticket/([a-f0-9]{32}))",
               [require_subject](const Request& req, Response& res) {
        auto owner = require_subject(req);
        forward_get(owner, "/matchmaking/tickets/" + req.matches[1].str(),
                    res, "matchmaking ticket not found");
    });

    server.Get("/api/matchmaking/queue-stats",
               [require_subject](const Request& req, Response& res) {
        auto subj = optional_subject(req, require_subject);
        forward_get(subj, with_query("/matchmaking/queue-stats", req.params),
                    res, "queue stats not found");
    });

    server.Post("/api/anticheat/heartbeat",
                [require_subject](const Request& req, Response& res) {
        auto owner = require_subject(req);
        json body = parse_json_body(req);
        if (!body.is_object() ||
            !body.contains("session_id") || !body["session_id"].is_string() ||
            body["session_id"].get<std::string>().empty() ||
            !body.contains("client_build") || !body["client_build"].is_string() ||
            body["client_build"].get<std::string>().empty() ||
            !body.contains("module_digest") || !body["module_digest"].is_string() ||
            body["module_digest"].get<std::string>().empty() ||
            !body.contains("integrity_status") || !body["integrity_status"].is_string()) {
            throw Problem(400, "invalid heartbeat payload");
        }

        const std::string integrity = body["integrity_status"].get<std::string>();
        if (integrity != "clean" && integrity != "flagged") {
            throw Problem(400, "invalid integrity status");
        }

        httplib::Headers headers{{"X-Subject", owner}};
        httplib::Client store(storage_host(), storage_port());
        apply_timeouts(store);
        relay_reply(store.Post("/anticheat/heartbeat", headers, body.dump(), "application/json"),
                    res, "anticheat endpoint not found");
    });

    server.Post(R"(/api/webhooks/([a-z0-9_]{3,32}))", [](const Request& req, Response& res) {
        const std::string partner = req.matches[1].str();
        if (!is_supported_partner(partner)) {
            throw Problem(404, "webhook partner not found");
        }
        if (req.get_header_value_count("X-Partner-Timestamp") != 1 ||
            req.get_header_value_count("X-Partner-Signature") != 1) {
            throw Problem(401, "invalid webhook signature");
        }

        const std::string ts_hdr = req.get_header_value("X-Partner-Timestamp");
        const std::string sig_hdr = req.get_header_value("X-Partner-Signature");
        if (!verify_partner_webhook(ts_hdr, req.body, sig_hdr, webhook_secret(),
                                    static_cast<int64_t>(std::time(nullptr)))) {
            throw Problem(401, "invalid webhook signature");
        }

        json payload;
        try {
            payload = json::parse(req.body);
        } catch (const json::parse_error&) {
            throw Problem(400, "invalid json payload");
        }
        if (!payload.is_object()) {
            throw Problem(400, "invalid json payload");
        }

        httplib::Headers headers{{"X-Subject", "studio_webhook"}};
        httplib::Client store(storage_host(), storage_port());
        apply_timeouts(store);
        relay_reply(store.Post("/webhooks/" + partner, headers, payload.dump(), "application/json"),
                    res, "webhook partner not found");
    });
}

} // namespace camera
