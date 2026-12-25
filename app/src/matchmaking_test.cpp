#include "matchmaking.hpp"
#include "media.hpp"

#include <cstdint>
#include <openssl/evp.h>
#include <openssl/hmac.h>
#include <stdexcept>
#include <string>

namespace {

void check(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

template <class F>
void rejected(int status, F operation) {
    try {
        operation();
    } catch (const camera::Problem& p) {
        check(p.status == status, "unexpected rejection status");
        return;
    }
    throw std::runtime_error("expected rejection");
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

std::string sign_webhook(const std::string& timestamp,
                         const std::string& body,
                         const std::string& secret) {
    const std::string input = timestamp + "." + body;
    unsigned char mac[EVP_MAX_MD_SIZE];
    unsigned int mac_len = 0;
    check(HMAC(EVP_sha256(),
               secret.data(),
               static_cast<int>(secret.size()),
               reinterpret_cast<const unsigned char*>(input.data()),
               input.size(),
               mac,
               &mac_len) != nullptr && mac_len == 32,
          "webhook test mac failed");
    return "sha256=" + hex_encode(mac, 32);
}

std::string decode_b64u(const std::string& encoded) {
    std::string padded = encoded;
    for (char& c : padded) {
        if (c == '-') c = '+';
        else if (c == '_') c = '/';
    }
    const size_t pad_needed = (4 - (padded.size() % 4)) % 4;
    padded.append(pad_needed, '=');

    std::string raw(padded.size(), '\0');
    const int n = EVP_DecodeBlock(reinterpret_cast<unsigned char*>(raw.data()),
                                  reinterpret_cast<const unsigned char*>(padded.data()),
                                  static_cast<int>(padded.size()));
    check(n >= 0, "base64url decode failed");
    size_t actual_len = static_cast<size_t>(n);
    if (actual_len >= pad_needed) {
        actual_len -= pad_needed;
    }
    raw.resize(actual_len);
    return raw;
}

} // namespace

int main() {
    using namespace camera;

    const std::string key = "studio-udp-session-ticket-key-2026";
    const std::string token =
        mint_session_ticket("alice", "us-west", "ranked_capture", 1893456000, key);

    const size_t dot = token.find('.');
    check(dot != std::string::npos, "missing token delimiter");
    const std::string payload_b64u = token.substr(0, dot);
    const std::string sig_hex = token.substr(dot + 1);
    check(payload_b64u.find('=') == std::string::npos, "unexpected base64 padding");
    check(sig_hex.size() == 64, "unexpected signature hex length");

    const std::string claims = decode_b64u(payload_b64u);
    check(claims == "v=1|sub=alice|role=player|region=us-west|playlist=ranked_capture|exp=1893456000",
          "unexpected canonical ticket claims");

    rejected(400, [&] {
        mint_session_ticket("alice", "ap-southeast", "ranked_capture", 1893456000, key);
    });
    rejected(400, [&] {
        mint_session_ticket("alice", "us-east", "", 1893456000, key);
    });

    const std::string secret = "studio-partner-webhook-secret-2026";
    const std::string ts = "1796400100";
    const std::string body = R"({"event":"drop_claimed","player":"alice","reward_id":"lens_gold"})";
    const std::string valid_sig = sign_webhook(ts, body, secret);

    check(verify_partner_webhook(ts, body, valid_sig, secret, 1796400220),
          "valid partner webhook rejected");
    check(!verify_partner_webhook(ts, body, valid_sig, secret, 1796400450),
          "stale partner webhook accepted");

    std::string wrong_sig = valid_sig;
    wrong_sig.back() = (wrong_sig.back() == '0') ? '1' : '0';
    check(!verify_partner_webhook(ts, body, wrong_sig, secret, 1796400220),
          "mismatched partner webhook signature accepted");
    check(!verify_partner_webhook("invalid", body, valid_sig, secret, 1796400220),
          "non-numeric timestamp accepted");

    return 0;
}
