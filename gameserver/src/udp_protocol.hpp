#pragma once

#include <array>
#include <cctype>
#include <cstdint>
#include <cstring>
#include <map>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

namespace studio_udp {

constexpr uint8_t kMagic0 = 0x47;  // 'G'
constexpr uint8_t kMagic1 = 0x53;  // 'S'
constexpr uint8_t kProtocolVersion = 0x01;
constexpr size_t kHeaderSize = 8;

constexpr uint8_t kOpClientJoin = 0x01;
constexpr uint8_t kOpStateTick = 0x02;
constexpr uint8_t kOpCameraSync = 0x03;
constexpr uint8_t kOpDiagConsole = 0x04;
constexpr uint8_t kOpTicketJoin = 0x05;

constexpr uint8_t kOpClientJoinReply = 0x81;
constexpr uint8_t kOpStateTickReply = 0x82;
constexpr uint8_t kOpCameraSyncReply = 0x83;
constexpr uint8_t kOpDiagConsoleReply = 0x84;
constexpr uint8_t kOpTicketJoinReply = 0x85;

struct DatagramFrame {
    uint8_t version = 0;
    uint8_t opcode = 0;
    uint32_t sequence = 0;
    nlohmann::json payload;
};

struct SessionTicketClaims {
    std::string subject;
    std::string role;
    std::string region;
    std::string playlist;
    int64_t expires_at = 0;
};

inline uint32_t read_be32(const uint8_t* p) {
    return (static_cast<uint32_t>(p[0]) << 24) |
           (static_cast<uint32_t>(p[1]) << 16) |
           (static_cast<uint32_t>(p[2]) << 8) |
           static_cast<uint32_t>(p[3]);
}

inline void write_be32(uint8_t* p, uint32_t v) {
    p[0] = static_cast<uint8_t>((v >> 24) & 0xFFu);
    p[1] = static_cast<uint8_t>((v >> 16) & 0xFFu);
    p[2] = static_cast<uint8_t>((v >> 8) & 0xFFu);
    p[3] = static_cast<uint8_t>(v & 0xFFu);
}

inline std::vector<uint8_t> pack_datagram(uint8_t opcode, uint32_t sequence, const nlohmann::json& payload) {
    const std::string body = payload.dump();
    std::vector<uint8_t> packet(kHeaderSize + body.size());
    packet[0] = kMagic0;
    packet[1] = kMagic1;
    packet[2] = kProtocolVersion;
    packet[3] = opcode;
    write_be32(&packet[4], sequence);
    if (!body.empty()) {
        std::memcpy(packet.data() + kHeaderSize, body.data(), body.size());
    }
    return packet;
}

inline bool unpack_datagram(const uint8_t* data, size_t len, DatagramFrame& out) {
    if (len < kHeaderSize || data[0] != kMagic0 || data[1] != kMagic1 || data[2] != kProtocolVersion) {
        return false;
    }
    out.version = data[2];
    out.opcode = data[3];
    out.sequence = read_be32(&data[4]);
    if (len == kHeaderSize) {
        out.payload = nlohmann::json::object();
        return true;
    }
    const std::string text(reinterpret_cast<const char*>(data + kHeaderSize), len - kHeaderSize);
    out.payload = nlohmann::json::parse(text, nullptr, false);
    if (out.payload.is_discarded() || !out.payload.is_object()) {
        return false;
    }
    return true;
}

namespace detail {

inline uint32_t rotr32(uint32_t x, uint32_t n) {
    return (x >> n) | (x << (32u - n));
}

inline bool hex_nibble(char c, uint8_t& out) {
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

inline bool hex_decode_32(const std::string& hex, std::array<uint8_t, 32>& out) {
    if (hex.size() != 64) {
        return false;
    }
    for (size_t i = 0; i < 32; ++i) {
        uint8_t hi = 0;
        uint8_t lo = 0;
        if (!hex_nibble(hex[i * 2], hi) || !hex_nibble(hex[i * 2 + 1], lo)) {
            return false;
        }
        out[i] = static_cast<uint8_t>((hi << 4) | lo);
    }
    return true;
}

inline int b64u_value(unsigned char c) {
    if (c >= 'A' && c <= 'Z') return static_cast<int>(c - 'A');
    if (c >= 'a' && c <= 'z') return static_cast<int>(26 + (c - 'a'));
    if (c >= '0' && c <= '9') return static_cast<int>(52 + (c - '0'));
    if (c == '-') return 62;
    if (c == '_') return 63;
    return -1;
}

inline bool parse_positive_int64(const std::string& text, int64_t& out) {
    if (text.empty() || text.size() > 15) {
        return false;
    }
    int64_t v = 0;
    for (unsigned char c : text) {
        if (!std::isdigit(c)) {
            return false;
        }
        v = v * 10 + static_cast<int64_t>(c - '0');
    }
    out = v;
    return true;
}

}  // namespace detail

inline std::string hex_encode(const uint8_t* data, size_t len) {
    static constexpr char kHex[] = "0123456789abcdef";
    std::string out;
    out.reserve(len * 2);
    for (size_t i = 0; i < len; ++i) {
        out.push_back(kHex[(data[i] >> 4) & 0x0Fu]);
        out.push_back(kHex[data[i] & 0x0Fu]);
    }
    return out;
}

inline std::string base64url_encode(const std::string& input) {
    static constexpr char kAlphabet[] =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
    const auto* bytes = reinterpret_cast<const uint8_t*>(input.data());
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

inline bool base64url_decode(const std::string& input, std::string& out) {
    size_t clean_len = input.size();
    while (clean_len > 0 && input[clean_len - 1] == '=') {
        --clean_len;
    }
    if ((clean_len % 4) == 1) {
        return false;
    }

    out.clear();
    out.reserve((clean_len * 3) / 4);

    size_t i = 0;
    while (i + 4 <= clean_len) {
        const int a = detail::b64u_value(static_cast<unsigned char>(input[i]));
        const int b = detail::b64u_value(static_cast<unsigned char>(input[i + 1]));
        const int c = detail::b64u_value(static_cast<unsigned char>(input[i + 2]));
        const int d = detail::b64u_value(static_cast<unsigned char>(input[i + 3]));
        if (a < 0 || b < 0 || c < 0 || d < 0) {
            return false;
        }
        const uint32_t triple = (static_cast<uint32_t>(a) << 18) |
                                (static_cast<uint32_t>(b) << 12) |
                                (static_cast<uint32_t>(c) << 6) |
                                static_cast<uint32_t>(d);
        out.push_back(static_cast<char>((triple >> 16) & 0xFFu));
        out.push_back(static_cast<char>((triple >> 8) & 0xFFu));
        out.push_back(static_cast<char>(triple & 0xFFu));
        i += 4;
    }

    const size_t rem = clean_len - i;
    if (rem == 2) {
        const int a = detail::b64u_value(static_cast<unsigned char>(input[i]));
        const int b = detail::b64u_value(static_cast<unsigned char>(input[i + 1]));
        if (a < 0 || b < 0) {
            return false;
        }
        out.push_back(static_cast<char>(((a << 2) | (b >> 4)) & 0xFF));
    } else if (rem == 3) {
        const int a = detail::b64u_value(static_cast<unsigned char>(input[i]));
        const int b = detail::b64u_value(static_cast<unsigned char>(input[i + 1]));
        const int c = detail::b64u_value(static_cast<unsigned char>(input[i + 2]));
        if (a < 0 || b < 0 || c < 0) {
            return false;
        }
        out.push_back(static_cast<char>(((a << 2) | (b >> 4)) & 0xFF));
        out.push_back(static_cast<char>((((b & 0x0F) << 4) | (c >> 2)) & 0xFF));
    }

    return true;
}

inline std::array<uint8_t, 32> sha256(const uint8_t* data, size_t len) {
    static constexpr std::array<uint32_t, 64> kRoundConstants = {
        0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u,
        0x3956c25bu, 0x59f111f1u, 0x923f82a4u, 0xab1c5ed5u,
        0xd807aa98u, 0x12835b01u, 0x243185beu, 0x550c7dc3u,
        0x72be5d74u, 0x80deb1feu, 0x9bdc06a7u, 0xc19bf174u,
        0xe49b69c1u, 0xefbe4786u, 0x0fc19dc6u, 0x240ca1ccu,
        0x2de92c6fu, 0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau,
        0x983e5152u, 0xa831c66du, 0xb00327c8u, 0xbf597fc7u,
        0xc6e00bf3u, 0xd5a79147u, 0x06ca6351u, 0x14292967u,
        0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu, 0x53380d13u,
        0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u,
        0xa2bfe8a1u, 0xa81a664bu, 0xc24b8b70u, 0xc76c51a3u,
        0xd192e819u, 0xd6990624u, 0xf40e3585u, 0x106aa070u,
        0x19a4c116u, 0x1e376c08u, 0x2748774cu, 0x34b0bcb5u,
        0x391c0cb3u, 0x4ed8aa4au, 0x5b9cca4fu, 0x682e6ff3u,
        0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u,
        0x90befffau, 0xa4506cebu, 0xbef9a3f7u, 0xc67178f2u,
    };

    std::array<uint32_t, 8> state = {
        0x6a09e667u, 0xbb67ae85u, 0x3c6ef372u, 0xa54ff53au,
        0x510e527fu, 0x9b05688cu, 0x1f83d9abu, 0x5be0cd19u,
    };

    std::vector<uint8_t> padded;
    padded.reserve(((len + 9 + 63) / 64) * 64);
    if (len > 0) {
        padded.insert(padded.end(), data, data + len);
    }
    padded.push_back(0x80u);
    while ((padded.size() % 64) != 56) {
        padded.push_back(0x00u);
    }
    const uint64_t bit_len = static_cast<uint64_t>(len) * 8u;
    for (int shift = 56; shift >= 0; shift -= 8) {
        padded.push_back(static_cast<uint8_t>((bit_len >> shift) & 0xFFu));
    }

    std::array<uint32_t, 64> w{};
    for (size_t offset = 0; offset < padded.size(); offset += 64) {
        const uint8_t* block = padded.data() + offset;
        for (size_t i = 0; i < 16; ++i) {
            w[i] = read_be32(block + i * 4);
        }
        for (size_t i = 16; i < 64; ++i) {
            const uint32_t s0 = detail::rotr32(w[i - 15], 7) ^
                                detail::rotr32(w[i - 15], 18) ^
                                (w[i - 15] >> 3);
            const uint32_t s1 = detail::rotr32(w[i - 2], 17) ^
                                detail::rotr32(w[i - 2], 19) ^
                                (w[i - 2] >> 10);
            w[i] = w[i - 16] + s0 + w[i - 7] + s1;
        }

        uint32_t a = state[0];
        uint32_t b = state[1];
        uint32_t c = state[2];
        uint32_t d = state[3];
        uint32_t e = state[4];
        uint32_t f = state[5];
        uint32_t g = state[6];
        uint32_t h = state[7];

        for (size_t i = 0; i < 64; ++i) {
            const uint32_t s1 = detail::rotr32(e, 6) ^ detail::rotr32(e, 11) ^ detail::rotr32(e, 25);
            const uint32_t ch = (e & f) ^ ((~e) & g);
            const uint32_t temp1 = h + s1 + ch + kRoundConstants[i] + w[i];
            const uint32_t s0 = detail::rotr32(a, 2) ^ detail::rotr32(a, 13) ^ detail::rotr32(a, 22);
            const uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
            const uint32_t temp2 = s0 + maj;

            h = g;
            g = f;
            f = e;
            e = d + temp1;
            d = c;
            c = b;
            b = a;
            a = temp1 + temp2;
        }

        state[0] += a;
        state[1] += b;
        state[2] += c;
        state[3] += d;
        state[4] += e;
        state[5] += f;
        state[6] += g;
        state[7] += h;
    }

    std::array<uint8_t, 32> digest{};
    for (size_t i = 0; i < 8; ++i) {
        write_be32(digest.data() + i * 4, state[i]);
    }
    return digest;
}

inline std::array<uint8_t, 32> sha256(const std::string& input) {
    return sha256(reinterpret_cast<const uint8_t*>(input.data()), input.size());
}

inline std::array<uint8_t, 32> hmac_sha256(const std::string& key, const std::string& message) {
    std::array<uint8_t, 64> key_block{};
    if (key.size() > 64) {
        const auto hashed = sha256(key);
        std::memcpy(key_block.data(), hashed.data(), hashed.size());
    } else if (!key.empty()) {
        std::memcpy(key_block.data(), key.data(), key.size());
    }

    std::vector<uint8_t> inner_input(64 + message.size());
    for (size_t i = 0; i < 64; ++i) {
        inner_input[i] = static_cast<uint8_t>(key_block[i] ^ 0x36u);
    }
    if (!message.empty()) {
        std::memcpy(inner_input.data() + 64, message.data(), message.size());
    }
    const auto inner_digest = sha256(inner_input.data(), inner_input.size());

    std::array<uint8_t, 96> outer_input{};
    for (size_t i = 0; i < 64; ++i) {
        outer_input[i] = static_cast<uint8_t>(key_block[i] ^ 0x5cu);
    }
    std::memcpy(outer_input.data() + 64, inner_digest.data(), inner_digest.size());
    return sha256(outer_input.data(), outer_input.size());
}

inline bool verify_session_ticket(const std::string& token,
                                  const std::string& hmac_key,
                                  int64_t now_epoch_sec,
                                  SessionTicketClaims& out) {
    const size_t dot = token.find('.');
    if (dot == std::string::npos || dot == 0 || token.find('.', dot + 1) != std::string::npos) {
        return false;
    }

    const std::string payload_b64u = token.substr(0, dot);
    const std::string sig_hex = token.substr(dot + 1);
    std::array<uint8_t, 32> provided{};
    if (!detail::hex_decode_32(sig_hex, provided)) {
        return false;
    }

    const auto expected = hmac_sha256(hmac_key, payload_b64u);
    uint8_t diff = 0;
    for (size_t i = 0; i < 32; ++i) {
        diff |= static_cast<uint8_t>(expected[i] ^ provided[i]);
    }
    if (diff != 0) {
        return false;
    }

    std::string canonical;
    if (!base64url_decode(payload_b64u, canonical) || canonical.empty()) {
        return false;
    }

    std::map<std::string, std::string> claims;
    size_t start = 0;
    while (start <= canonical.size()) {
        const size_t bar = canonical.find('|', start);
        const std::string seg = (bar == std::string::npos)
                                    ? canonical.substr(start)
                                    : canonical.substr(start, bar - start);
        const size_t pos = seg.find('=');
        if (pos == std::string::npos || pos == 0) {
            return false;
        }
        claims[seg.substr(0, pos)] = seg.substr(pos + 1);
        if (bar == std::string::npos) {
            break;
        }
        start = bar + 1;
    }

    if (claims["v"] != "1" ||
        claims["sub"].empty() ||
        claims["role"].empty() ||
        claims["region"].empty() ||
        claims["playlist"].empty()) {
        return false;
    }

    int64_t exp_val = 0;
    if (!detail::parse_positive_int64(claims["exp"], exp_val) || exp_val <= now_epoch_sec) {
        return false;
    }

    out.subject = claims["sub"];
    out.role = claims["role"];
    out.region = claims["region"];
    out.playlist = claims["playlist"];
    out.expires_at = exp_val;
    return true;
}

}  // namespace studio_udp
