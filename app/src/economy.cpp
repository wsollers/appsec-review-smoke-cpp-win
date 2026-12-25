#include "economy.hpp"
#include <array>
#include <cctype>
#include <cstdlib>
#include <ctime>
#include <limits>
#include <openssl/crypto.h>
#include <openssl/evp.h>
#include <openssl/hmac.h>
#include <regex>
#include <stdexcept>
#include <unordered_map>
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

std::string store_hmac_key() {
    const char* key = std::getenv("STUDIO_STORE_HMAC_KEY");
    return (key && *key) ? std::string(key) : std::string("studio-local-store-hmac-key-2026");
}

std::string hex_encode(const unsigned char* data, size_t len) {
    static constexpr char kHex[] = "0123456789abcdef";
    std::string out;
    out.reserve(len * 2);
    for (size_t i = 0; i < len; ++i) {
        out.push_back(kHex[(data[i] >> 4) & 0x0F]);
        out.push_back(kHex[data[i] & 0x0F]);
    }
    return out;
}

int hex_nibble(unsigned char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return 10 + (c - 'a');
    if (c >= 'A' && c <= 'F') return 10 + (c - 'A');
    return -1;
}

std::vector<uint8_t> hex_decode(const std::string& hex, const char* err_msg) {
    if (hex.size() % 2 != 0) throw Problem(400, err_msg);
    std::vector<uint8_t> out;
    out.reserve(hex.size() / 2);
    for (size_t i = 0; i < hex.size(); i += 2) {
        int hi = hex_nibble(static_cast<unsigned char>(hex[i]));
        int lo = hex_nibble(static_cast<unsigned char>(hex[i + 1]));
        if (hi < 0 || lo < 0) throw Problem(400, err_msg);
        out.push_back(static_cast<uint8_t>((hi << 4) | lo));
    }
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

std::string base64_decode_str(const std::string& input, const char* err_msg) {
    if (input.empty() || input.size() % 4 != 0) throw Problem(400, err_msg);
    std::string out;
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
            out.push_back(static_cast<char>((v0 << 2) | (v1 >> 4)));
        } else if (c3 == '=') {
            const int v2 = b64_value(c2);
            if (!last || v2 < 0) throw Problem(400, err_msg);
            out.push_back(static_cast<char>((v0 << 2) | (v1 >> 4)));
            out.push_back(static_cast<char>(((v1 & 0x0F) << 4) | (v2 >> 2)));
        } else {
            const int v2 = b64_value(c2);
            const int v3 = b64_value(c3);
            if (v2 < 0 || v3 < 0) throw Problem(400, err_msg);
            out.push_back(static_cast<char>((v0 << 2) | (v1 >> 4)));
            out.push_back(static_cast<char>(((v1 & 0x0F) << 4) | (v2 >> 2)));
            out.push_back(static_cast<char>(((v2 & 0x03) << 6) | v3));
        }
    }
    return out;
}

std::array<unsigned char, 32> hmac_sha256_raw(const std::string& key, const std::string& message) {
    unsigned char mac[EVP_MAX_MD_SIZE];
    unsigned int mac_len = 0;
    if (!HMAC(EVP_sha256(),
              key.data(),
              static_cast<int>(key.size()),
              reinterpret_cast<const unsigned char*>(message.data()),
              message.size(),
              mac,
              &mac_len) || mac_len != 32) {
        throw std::runtime_error("hmac digest failed");
    }
    std::array<unsigned char, 32> out{};
    for (size_t i = 0; i < 32; ++i) out[i] = mac[i];
    return out;
}

int64_t read_int64(const json& val, const char* err_msg) {
    if (!val.is_number_integer()) throw Problem(400, err_msg);
    if (val.is_number_unsigned()) {
        const uint64_t u = val.get<uint64_t>();
        if (u > static_cast<uint64_t>(std::numeric_limits<int64_t>::max()))
            throw Problem(400, err_msg);
        return static_cast<int64_t>(u);
    }
    return val.get<int64_t>();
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

void relay_economy_reply(const httplib::Result& reply, Response& res,
                         const char* missing_msg,
                         const char* conflict_fallback = "request conflict") {
    if (!reply || reply->status >= 500) throw Problem(503, "storage service unavailable");
    if (reply->status == 404) {
        const std::string msg = extract_backend_error(reply->body, missing_msg);
        throw Problem(404, msg.c_str());
    }
    if (reply->status == 409) {
        const std::string msg = extract_backend_error(reply->body, conflict_fallback);
        throw Problem(409, msg.c_str());
    }
    if (reply->status == 400 || reply->status == 422) {
        const std::string msg = extract_backend_error(reply->body, "invalid request payload");
        throw Problem(reply->status, msg.c_str());
    }
    if (reply->status >= 400) throw Problem(502, "storage rejected request");
    res.status = reply->status;
    if (reply->status != 204) {
        const auto ct = reply->get_header_value("Content-Type");
        res.set_content(reply->body, ct.empty() ? "application/json" : ct.c_str());
    }
}

} // namespace

namespace camera {

CheckoutOrder compute_checkout_order(const std::string& sku_id, int64_t quantity) {
    static const std::unordered_map<std::string, int32_t> kCatalog{
        {"starter_pack", 500},
        {"founder_pack", 1500},
        {"desert_camo", 300},
        {"glacial_rig", 1200},
    };
    const auto it = kCatalog.find(sku_id);
    if (it == kCatalog.end()) throw Problem(404, "store item not found");
    if (quantity <= 0) throw Problem(400, "quantity must be positive");
    if (quantity > 5000000) throw Problem(400, "quantity exceeds order limit");

    const int32_t unit_price = it->second;
    const uint32_t total_cost = static_cast<uint32_t>(quantity) * static_cast<uint32_t>(unit_price);
    return CheckoutOrder{sku_id, quantity, unit_price, total_cost};
}

std::string compute_hmac_sha256_hex(const std::string& key, const std::string& message) {
    const auto mac = hmac_sha256_raw(key, message);
    return hex_encode(mac.data(), mac.size());
}

VerifiedStoreReceipt verify_store_receipt(const std::string& receipt_b64,
                                          const std::string& signature_hex,
                                          const std::string& expected_owner,
                                          const std::string& hmac_key,
                                          int64_t now_epoch) {
    const std::vector<uint8_t> sig_bytes = hex_decode(signature_hex, "invalid receipt signature");
    const auto mac = hmac_sha256_raw(hmac_key, receipt_b64);
    if (sig_bytes.size() != 32 || CRYPTO_memcmp(mac.data(), sig_bytes.data(), 32) != 0) {
        throw Problem(403, "receipt signature verification failed");
    }

    const std::string decoded = base64_decode_str(receipt_b64, "invalid receipt encoding");
    json claims;
    try {
        claims = json::parse(decoded);
    } catch (const json::parse_error&) {
        throw Problem(400, "invalid receipt payload");
    }
    if (!claims.is_object()) throw Problem(400, "invalid receipt payload");

    if (!claims.contains("receipt_id") || !claims["receipt_id"].is_string() ||
        !claims.contains("sub") || !claims["sub"].is_string() ||
        !claims.contains("sku_id") || !claims["sku_id"].is_string() ||
        !claims.contains("quantity") || !claims.contains("exp")) {
        throw Problem(400, "invalid receipt payload");
    }

    const std::string receipt_id = claims["receipt_id"].get<std::string>();
    const std::string sub = claims["sub"].get<std::string>();
    const std::string sku_id = claims["sku_id"].get<std::string>();
    const int64_t qty = read_int64(claims["quantity"], "invalid receipt quantity");
    const int64_t exp = read_int64(claims["exp"], "invalid receipt expiration");

    static const std::regex kReceiptIdRe(R"(^[A-Za-z0-9_-]{4,64}$)");
    static const std::regex kSkuIdRe(R"(^[A-Za-z0-9_-]{2,48}$)");
    if (!std::regex_match(receipt_id, kReceiptIdRe))
        throw Problem(400, "invalid receipt identifier");
    if (!std::regex_match(sku_id, kSkuIdRe))
        throw Problem(400, "invalid receipt sku");
    if (qty < 1 || qty > 100)
        throw Problem(400, "invalid receipt quantity");

    if (sub != expected_owner) throw Problem(403, "receipt subject mismatch");
    if (exp <= now_epoch) throw Problem(400, "receipt expired");

    return VerifiedStoreReceipt{receipt_id, sub, sku_id, static_cast<int32_t>(qty), exp};
}

void register_economy_routes(httplib::Server& server, SubjectResolver require_subject) {
    server.Get("/api/economy/wallet", [require_subject](const Request& req, Response& res) {
        const auto owner = require_subject(req);
        httplib::Headers headers{{"X-Subject", owner}};
        httplib::Client store(storage_host(), storage_port());
        apply_timeouts(store);
        relay_economy_reply(store.Get("/economy/wallet", headers), res, "wallet not found");
    });

    server.Get("/api/economy/entitlements", [require_subject](const Request& req, Response& res) {
        const auto owner = require_subject(req);
        httplib::Headers headers{{"X-Subject", owner}};
        httplib::Client store(storage_host(), storage_port());
        apply_timeouts(store);
        relay_economy_reply(store.Get("/economy/entitlements", headers), res, "entitlements not found");
    });

    server.Post("/api/economy/checkout", [require_subject](const Request& req, Response& res) {
        const auto owner = require_subject(req);
        const json body = parse_json_object(req);
        if (!body.contains("sku_id") || !body["sku_id"].is_string() || !body.contains("quantity")) {
            throw Problem(400, "expected sku_id and quantity");
        }

        json idem = nullptr;
        if (req.has_header("Idempotency-Key")) {
            if (req.get_header_value_count("Idempotency-Key") != 1)
                throw Problem(400, "invalid idempotency key");
            const std::string key_val = req.get_header_value("Idempotency-Key");
            static const std::regex kIdemRe(R"(^[A-Za-z0-9._:-]{1,64}$)");
            if (!std::regex_match(key_val, kIdemRe))
                throw Problem(400, "invalid idempotency key");
            idem = key_val;
        }

        const std::string sku_id = body["sku_id"].get<std::string>();
        const int64_t quantity = read_int64(body["quantity"], "invalid quantity");
        const CheckoutOrder order = compute_checkout_order(sku_id, quantity);

        json payload{
            {"sku_id", order.sku_id},
            {"quantity", order.quantity},
            {"unit_price", order.unit_price},
            {"total_cost", order.total_cost},
            {"idempotency_key", idem},
        };
        httplib::Headers headers{{"X-Subject", owner}};
        httplib::Client store(storage_host(), storage_port());
        apply_timeouts(store);
        relay_economy_reply(
            store.Post("/economy/checkout", headers, payload.dump(), "application/json"),
            res, "store item not found");
    });

    server.Post("/api/economy/gift", [require_subject](const Request& req, Response& res) {
        const auto owner = require_subject(req);
        const json body = parse_json_object(req);
        if (!body.contains("recipient") || !body["recipient"].is_string() || !body.contains("amount")) {
            throw Problem(400, "expected recipient and amount");
        }
        const std::string recipient = body["recipient"].get<std::string>();
        if (recipient != "alice" && recipient != "bob") {
            throw Problem(400, "invalid gift recipient");
        }
        const int64_t amount = read_int64(body["amount"], "invalid gift amount");
        if (amount < 1 || amount > 100000) {
            throw Problem(400, "gift amount out of range");
        }

        std::string note;
        if (body.contains("note") && !body["note"].is_null()) {
            if (!body["note"].is_string()) throw Problem(400, "invalid gift note");
            note = body["note"].get<std::string>();
        }

        json payload{
            {"recipient", recipient},
            {"amount", amount},
            {"note", note},
        };
        httplib::Headers headers{{"X-Subject", owner}};
        httplib::Client store(storage_host(), storage_port());
        apply_timeouts(store);
        relay_economy_reply(
            store.Post("/economy/gift", headers, payload.dump(), "application/json"),
            res, "wallet not found");
    });

    server.Post("/api/economy/redeem-receipt", [require_subject](const Request& req, Response& res) {
        const auto owner = require_subject(req);
        const json body = parse_json_object(req);
        if (!body.contains("receipt_b64") || !body["receipt_b64"].is_string() ||
            !body.contains("signature_hex") || !body["signature_hex"].is_string()) {
            throw Problem(400, "expected receipt_b64 and signature_hex");
        }
        if (body.contains("client_sku_hint") &&
            !body["client_sku_hint"].is_null() &&
            !body["client_sku_hint"].is_string()) {
            throw Problem(400, "invalid client_sku_hint");
        }

        const std::string receipt_b64 = body["receipt_b64"].get<std::string>();
        const std::string signature_hex = body["signature_hex"].get<std::string>();
        const auto vr = verify_store_receipt(
            receipt_b64, signature_hex, owner, store_hmac_key(), static_cast<int64_t>(std::time(nullptr)));

        json payload{
            {"receipt_id", vr.receipt_id},
            {"sku_id", vr.sku_id},
            {"quantity", vr.quantity},
        };
        httplib::Headers headers{{"X-Subject", owner}};
        httplib::Client store(storage_host(), storage_port());
        apply_timeouts(store);
        relay_economy_reply(
            store.Post("/economy/redeem-receipt", headers, payload.dump(), "application/json"),
            res, "entitlement not found", "receipt already redeemed");
    });
}

} // namespace camera
