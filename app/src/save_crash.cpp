#include "save_crash.hpp"
#include <algorithm>
#include <array>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <iomanip>
#include <openssl/evp.h>
#include <sstream>
#include <stdexcept>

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

std::string hex_encode(const uint8_t* data, size_t len) {
    static constexpr char kHex[] = "0123456789abcdef";
    std::string out;
    out.reserve(len * 2);
    for (size_t i = 0; i < len; ++i) {
        out.push_back(kHex[(data[i] >> 4) & 0x0F]);
        out.push_back(kHex[data[i] & 0x0F]);
    }
    return out;
}

std::string sha256_hex(const std::string& data) {
    unsigned char digest[EVP_MAX_MD_SIZE];
    unsigned int digest_len = 0;
    if (!EVP_Digest(data.data(), data.size(), digest, &digest_len, EVP_sha256(), nullptr) ||
        digest_len != 32) {
        throw std::runtime_error("sha256 digest failed");
    }
    return hex_encode(digest, digest_len);
}

std::string base64_encode(const std::string& raw) {
    if (raw.empty()) return {};
    std::string out(4 * ((raw.size() + 2) / 3) + 1, '\0');
    const int len = EVP_EncodeBlock(reinterpret_cast<unsigned char*>(out.data()),
                                    reinterpret_cast<const unsigned char*>(raw.data()),
                                    static_cast<int>(raw.size()));
    if (len < 0) throw std::runtime_error("base64 encode failed");
    out.resize(static_cast<size_t>(len));
    return out;
}

int b64_value(unsigned char c) {
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return 26 + (c - 'a');
    if (c >= '0' && c <= '9') return 52 + (c - '0');
    if (c == '+') return 62;
    if (c == '/') return 63;
    return -1;
}

std::vector<uint8_t> base64_decode_bytes(const std::string& input, const char* err_msg) {
    if (input.empty() || input.size() % 4 != 0) throw Problem(400, err_msg);
    std::vector<uint8_t> out;
    out.reserve((input.size() / 4) * 3);
    for (size_t i = 0; i < input.size(); i += 4) {
        const bool last = (i + 4 == input.size());
        const unsigned char c0 = static_cast<unsigned char>(input[i]);
        const unsigned char c1 = static_cast<unsigned char>(input[i + 1]);
        const unsigned char c2 = static_cast<unsigned char>(input[i + 2]);
        const unsigned char c3 = static_cast<unsigned char>(input[i + 3]);
        const int v0 = b64_value(c0);
        const int v1 = b64_value(c1);
        if (v0 < 0 || v1 < 0) throw Problem(400, err_msg);

        if (c2 == '=') {
            if (!last || c3 != '=') throw Problem(400, err_msg);
            out.push_back(static_cast<uint8_t>((v0 << 2) | (v1 >> 4)));
        } else if (c3 == '=') {
            const int v2 = b64_value(c2);
            if (!last || v2 < 0) throw Problem(400, err_msg);
            out.push_back(static_cast<uint8_t>((v0 << 2) | (v1 >> 4)));
            out.push_back(static_cast<uint8_t>(((v1 & 0x0F) << 4) | (v2 >> 2)));
        } else {
            const int v2 = b64_value(c2);
            const int v3 = b64_value(c3);
            if (v2 < 0 || v3 < 0) throw Problem(400, err_msg);
            out.push_back(static_cast<uint8_t>((v0 << 2) | (v1 >> 4)));
            out.push_back(static_cast<uint8_t>(((v1 & 0x0F) << 4) | (v2 >> 2)));
            out.push_back(static_cast<uint8_t>(((v2 & 0x03) << 6) | v3));
        }
    }
    return out;
}

uint32_t read_be32(const std::string& buf, size_t offset) {
    return (static_cast<uint32_t>(static_cast<uint8_t>(buf[offset])) << 24) |
           (static_cast<uint32_t>(static_cast<uint8_t>(buf[offset + 1])) << 16) |
           (static_cast<uint32_t>(static_cast<uint8_t>(buf[offset + 2])) << 8) |
           static_cast<uint32_t>(static_cast<uint8_t>(buf[offset + 3]));
}

uint32_t read_le32(const std::vector<uint8_t>& buf, size_t offset) {
    return static_cast<uint32_t>(buf[offset]) |
           (static_cast<uint32_t>(buf[offset + 1]) << 8) |
           (static_cast<uint32_t>(buf[offset + 2]) << 16) |
           (static_cast<uint32_t>(buf[offset + 3]) << 24);
}

json parse_json_object(const Request& req) {
    if (req.get_header_value_count("Content-Type") != 1)
        throw Problem(415, "expected application/json");
    const auto ct = req.get_header_value("Content-Type");
    if (ct != "application/json" && ct.rfind("application/json;", 0) != 0)
        throw Problem(415, "expected application/json");
    json body;
    try {
        body = json::parse(req.body);
    } catch (const json::parse_error&) {
        throw Problem(400, "invalid json payload");
    }
    if (!body.is_object()) throw Problem(400, "expected json object");
    return body;
}

std::string extract_backend_error(const std::string& body, const char* fallback) {
    try {
        auto err = json::parse(body);
        if (err.is_object() && err.contains("error") && err["error"].is_string()) {
            return err["error"].get<std::string>();
        }
    } catch (const std::exception&) {}
    return fallback;
}

void relay_reply(const httplib::Result& reply, Response& res,
                 const char* missing_msg,
                 const char* default_content_type = "application/json") {
    if (!reply || reply->status >= 500) throw Problem(503, "storage service unavailable");
    if (reply->status == 404) {
        const std::string msg = extract_backend_error(reply->body, missing_msg);
        throw Problem(404, msg.c_str());
    }
    if (reply->status == 400 || reply->status == 409 || reply->status == 413 || reply->status == 422) {
        const std::string msg = extract_backend_error(reply->body, "invalid request payload");
        throw Problem(reply->status, msg.c_str());
    }
    if (reply->status >= 400) throw Problem(502, "storage rejected request");
    res.status = reply->status;
    if (reply->status != 204) {
        const auto ct = reply->get_header_value("Content-Type");
        res.set_content(reply->body, ct.empty() ? default_content_type : ct.c_str());
    }
}

} // namespace

namespace camera {

ParsedSaveSlot parse_save_container(const std::string& raw) {
    if (raw.size() > kMaxSaveWireBytes) throw Problem(413, "save container exceeds wire limit");
    if (raw.size() < 14) throw Problem(400, "invalid save container header");
    if (raw.compare(0, 4, "SAV1") != 0) throw Problem(400, "invalid save container magic");

    const uint8_t version = static_cast<uint8_t>(raw[4]);
    const uint8_t chunk_count = static_cast<uint8_t>(raw[5]);
    if (version != 1) throw Problem(400, "unsupported save container version");
    if (chunk_count > 8) throw Problem(400, "invalid save metadata chunk count");

    const uint32_t declared_state_bytes = read_be32(raw, 6);
    const uint32_t build_number = read_be32(raw, 10);
    if (declared_state_bytes == 0 || declared_state_bytes > kMaxSaveStateBytes) {
        throw Problem(413, "save state exceeds slot quota");
    }

    std::array<uint8_t, 512> summary_buf{};
    size_t summary_len = 0;
    size_t pos = 14;

    for (uint8_t i = 0; i < chunk_count; ++i) {
        if (pos > raw.size() || raw.size() - pos < 4) {
            throw Problem(400, "invalid save metadata chunk");
        }
        const uint16_t tag_id =
            (static_cast<uint16_t>(static_cast<uint8_t>(raw[pos])) << 8) |
            static_cast<uint8_t>(raw[pos + 1]);
        const int16_t chunk_len = static_cast<int16_t>(
            (static_cast<uint16_t>(static_cast<uint8_t>(raw[pos + 2])) << 8) |
            static_cast<uint8_t>(raw[pos + 3]));

        if (chunk_len > kMaxSaveMetaBytes ||
            static_cast<ptrdiff_t>(pos + 4) + chunk_len > static_cast<ptrdiff_t>(raw.size())) {
            throw Problem(400, "invalid save metadata chunk");
        }

        if (tag_id == 0x0001) {
            const uint16_t copy_n = static_cast<uint16_t>(chunk_len);
            if (copy_n > 0) {
                std::memcpy(summary_buf.data(), raw.data() + pos + 4, copy_n);
                summary_len = std::min<size_t>(copy_n, summary_buf.size());
            }
        }
        pos = static_cast<size_t>(static_cast<ptrdiff_t>(pos + 4) + chunk_len);
    }

    if (pos >= raw.size()) throw Problem(400, "empty save state stream");
    const size_t remaining = raw.size() - pos;
    if (remaining % 2 != 0) throw Problem(400, "invalid save state stream");

    std::vector<uint8_t> expanded;
    expanded.reserve(declared_state_bytes);
    for (size_t cur = pos; cur < raw.size(); cur += 2) {
        const uint8_t repeat_count = static_cast<uint8_t>(raw[cur]);
        const uint8_t value_byte = static_cast<uint8_t>(raw[cur + 1]);
        if (repeat_count == 0) throw Problem(400, "invalid save state run");
        if (expanded.size() + repeat_count > declared_state_bytes) {
            throw Problem(400, "save state length mismatch");
        }
        expanded.insert(expanded.end(), repeat_count, value_byte);
    }
    if (expanded.size() != declared_state_bytes) {
        throw Problem(400, "save state length mismatch");
    }

    return ParsedSaveSlot{
        build_number,
        declared_state_bytes,
        hex_encode(summary_buf.data(), summary_len),
        sha256_hex(raw),
    };
}

MinidumpSummary inspect_minidump_header(const std::vector<uint8_t>& dump) {
    if (dump.size() > 262144) throw Problem(413, "minidump exceeds size limit");
    if (dump.size() < 32) throw Problem(400, "invalid minidump header");

    const uint32_t magic = read_le32(dump, 0);
    if (magic != 0x504D444DU) throw Problem(400, "invalid minidump signature");

    const uint32_t version = read_le32(dump, 4);
    const uint32_t stream_count = read_le32(dump, 8);
    const uint32_t stream_dir_rva = read_le32(dump, 12);
    const uint32_t flags = read_le32(dump, 24);

    if (stream_count < 1 || stream_count > 16) {
        throw Problem(400, "invalid minidump stream count");
    }

    const uint64_t dir_end =
        static_cast<uint64_t>(stream_dir_rva) + static_cast<uint64_t>(stream_count) * 12ULL;
    if (stream_dir_rva < 32 || dir_end > dump.size()) {
        throw Problem(400, "invalid minidump directory");
    }

    for (uint32_t i = 0; i < stream_count; ++i) {
        const size_t entry_off = static_cast<size_t>(stream_dir_rva) + static_cast<size_t>(i) * 12U;
        const uint32_t stream_type = read_le32(dump, entry_off);
        const uint32_t data_size = read_le32(dump, entry_off + 4);
        const uint32_t rva = read_le32(dump, entry_off + 8);
        (void)stream_type;

        const uint64_t slice_end = static_cast<uint64_t>(rva) + static_cast<uint64_t>(data_size);
        if (slice_end > dump.size()) {
            throw Problem(400, "invalid minidump directory");
        }
    }

    return MinidumpSummary{version, stream_count, flags};
}

json scrub_crash_environment(const json& env) {
    if (!env.is_object()) return env;
    json scrubbed = env;
    static constexpr const char* kRedactedKeys[] = {
        "Authorization",
        "device_token",
        "USERPROFILE",
        "HOME",
    };
    for (const char* key : kRedactedKeys) {
        const auto it = scrubbed.find(key);
        if (it != scrubbed.end()) {
            *it = "[REDACTED]";
        }
    }
    return scrubbed;
}

void register_save_crash_routes(httplib::Server& server, SubjectResolver require_subject) {
    server.Get("/api/saves", [require_subject](const Request& req, Response& res) {
        const auto owner = require_subject(req);
        httplib::Headers headers{{"X-Subject", owner}};
        httplib::Client store(storage_host(), storage_port());
        apply_timeouts(store);
        relay_reply(store.Get("/saves", headers), res, "saves not found");
    });

    server.Get(R"(/api/saves/([A-Za-z0-9_-]{1,32}))",
               [require_subject](const Request& req, Response& res) {
        const auto owner = require_subject(req);
        const std::string slot = req.matches[1].str();
        httplib::Headers headers{{"X-Subject", owner}};
        httplib::Client store(storage_host(), storage_port());
        apply_timeouts(store);
        relay_reply(store.Get("/saves/" + slot, headers),
                    res, "save slot not found", "application/octet-stream");
    });

    server.Post(R"(/api/saves/([A-Za-z0-9_-]{1,32}))",
                [require_subject](const Request& req, Response& res) {
        const auto owner = require_subject(req);
        const std::string slot = req.matches[1].str();
        if (req.get_header_value_count("Content-Type") != 1 ||
            req.get_header_value("Content-Type") != "application/octet-stream") {
            throw Problem(415, "expected application/octet-stream");
        }

        const auto parsed = parse_save_container(req.body);
        json payload{
            {"build_number", parsed.build_number},
            {"state_bytes", parsed.state_bytes},
            {"summary_hex", parsed.summary_hex},
            {"checksum_sha256", parsed.checksum_sha256},
            {"blob_b64", base64_encode(req.body)},
        };
        httplib::Headers headers{{"X-Subject", owner}};
        httplib::Client store(storage_host(), storage_port());
        apply_timeouts(store);
        relay_reply(
            store.Post("/saves/" + slot, headers, payload.dump(), "application/json"),
            res, "save slot not found");
    });

    server.Post("/api/crashes", [require_subject](const Request& req, Response& res) {
        const auto subj = optional_subject(req, require_subject);
        const json body = parse_json_object(req);
        if (!body.contains("client_build") || !body["client_build"].is_string() ||
            !body.contains("exception_code") || !body["exception_code"].is_string() ||
            !body.contains("environment") || !body["environment"].is_object() ||
            !body.contains("minidump_b64") || !body["minidump_b64"].is_string()) {
            throw Problem(400, "invalid crash report payload");
        }

        const std::string client_build = body["client_build"].get<std::string>();
        const std::string exception_code = body["exception_code"].get<std::string>();
        if (client_build.empty() || exception_code.empty()) {
            throw Problem(400, "invalid crash report metadata");
        }

        json breadcrumbs = json::array();
        if (body.contains("breadcrumbs") && !body["breadcrumbs"].is_null()) {
            if (!body["breadcrumbs"].is_array()) {
                throw Problem(400, "invalid crash breadcrumbs");
            }
            breadcrumbs = body["breadcrumbs"];
        }

        const std::string raw_minidump_b64 = body["minidump_b64"].get<std::string>();
        const auto dump_bytes = base64_decode_bytes(raw_minidump_b64, "invalid minidump encoding");
        const auto md = inspect_minidump_header(dump_bytes);
        const json scrubbed_env = scrub_crash_environment(body["environment"]);

        json payload{
            {"client_build", client_build},
            {"exception_code", exception_code},
            {"environment", scrubbed_env},
            {"breadcrumbs", breadcrumbs},
            {"stream_count", md.stream_count},
            {"minidump_b64", raw_minidump_b64},
        };
        httplib::Headers headers{{"X-Subject", subj}};
        httplib::Client store(storage_host(), storage_port());
        apply_timeouts(store);
        relay_reply(
            store.Post("/crashes", headers, payload.dump(), "application/json"),
            res, "crash endpoint not found");
    });

    server.Get("/api/crashes", [require_subject](const Request& req, Response& res) {
        const auto owner = require_subject(req);
        httplib::Headers headers{{"X-Subject", owner}};
        httplib::Client store(storage_host(), storage_port());
        apply_timeouts(store);
        relay_reply(store.Get(with_query("/crashes", req.params), headers),
                    res, "crashes not found");
    });

    server.Get(R"(/api/crashes/([a-f0-9]{32}))",
               [require_subject](const Request& req, Response& res) {
        const auto owner = require_subject(req);
        httplib::Headers headers{{"X-Subject", owner}};
        httplib::Client store(storage_host(), storage_port());
        apply_timeouts(store);
        relay_reply(store.Get("/crashes/" + req.matches[1].str(), headers),
                    res, "crash report not found");
    });

    server.Get(R"(/api/crashes/([a-f0-9]{32})/minidump)",
               [require_subject](const Request& req, Response& res) {
        const auto owner = require_subject(req);
        httplib::Headers headers{{"X-Subject", owner}};
        httplib::Client store(storage_host(), storage_port());
        apply_timeouts(store);
        relay_reply(store.Get("/crashes/" + req.matches[1].str() + "/minidump", headers),
                    res, "crash minidump not found", "application/octet-stream");
    });
}

} // namespace camera
