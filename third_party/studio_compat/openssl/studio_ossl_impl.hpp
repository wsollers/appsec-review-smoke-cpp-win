#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

#define EVP_MAX_MD_SIZE 64

struct evp_md_st {
    int type;
    int md_size;
};
using EVP_MD = evp_md_st;

namespace studio_ossl_detail {

inline uint32_t rotr32(uint32_t x, uint32_t n) {
    return (x >> n) | (x << (32u - n));
}

inline uint32_t load_be32(const uint8_t* p) {
    return (static_cast<uint32_t>(p[0]) << 24) |
           (static_cast<uint32_t>(p[1]) << 16) |
           (static_cast<uint32_t>(p[2]) << 8) |
           static_cast<uint32_t>(p[3]);
}

inline void store_be32(uint8_t* p, uint32_t v) {
    p[0] = static_cast<uint8_t>((v >> 24) & 0xFFu);
    p[1] = static_cast<uint8_t>((v >> 16) & 0xFFu);
    p[2] = static_cast<uint8_t>((v >> 8) & 0xFFu);
    p[3] = static_cast<uint8_t>(v & 0xFFu);
}

inline void sha256_compute(const uint8_t* data, size_t len, uint8_t out[32]) {
    static constexpr uint32_t kK[64] = {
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

    uint32_t state[8] = {
        0x6a09e667u, 0xbb67ae85u, 0x3c6ef372u, 0xa54ff53au,
        0x510e527fu, 0x9b05688cu, 0x1f83d9abu, 0x5be0cd19u,
    };

    std::vector<uint8_t> padded;
    padded.reserve(((len + 9 + 63) / 64) * 64);
    if (len > 0 && data != nullptr) {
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

    uint32_t w[64]{};
    for (size_t off = 0; off < padded.size(); off += 64) {
        const uint8_t* blk = padded.data() + off;
        for (size_t i = 0; i < 16; ++i) {
            w[i] = load_be32(blk + i * 4);
        }
        for (size_t i = 16; i < 64; ++i) {
            const uint32_t s0 = rotr32(w[i - 15], 7) ^ rotr32(w[i - 15], 18) ^ (w[i - 15] >> 3);
            const uint32_t s1 = rotr32(w[i - 2], 17) ^ rotr32(w[i - 2], 19) ^ (w[i - 2] >> 10);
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
            const uint32_t s1 = rotr32(e, 6) ^ rotr32(e, 11) ^ rotr32(e, 25);
            const uint32_t ch = (e & f) ^ ((~e) & g);
            const uint32_t t1 = h + s1 + ch + kK[i] + w[i];
            const uint32_t s0 = rotr32(a, 2) ^ rotr32(a, 13) ^ rotr32(a, 22);
            const uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
            const uint32_t t2 = s0 + maj;

            h = g;
            g = f;
            f = e;
            e = d + t1;
            d = c;
            c = b;
            b = a;
            a = t1 + t2;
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

    for (size_t i = 0; i < 8; ++i) {
        store_be32(out + i * 4, state[i]);
    }
}

inline int b64_decode_val(unsigned char c) {
    if (c >= 'A' && c <= 'Z') return static_cast<int>(c - 'A');
    if (c >= 'a' && c <= 'z') return static_cast<int>(26 + (c - 'a'));
    if (c >= '0' && c <= '9') return static_cast<int>(52 + (c - '0'));
    if (c == '+') return 62;
    if (c == '/') return 63;
    return -1;
}

}  // namespace studio_ossl_detail

inline const EVP_MD* EVP_sha256() {
    static constexpr EVP_MD kSha256{672, 32};
    return &kSha256;
}

inline int EVP_Digest(const void* data,
                      size_t count,
                      unsigned char* md,
                      unsigned int* size,
                      const EVP_MD* type,
                      void* impl) {
    (void)impl;
    if (md == nullptr || type == nullptr || type->md_size != 32) {
        return 0;
    }
    studio_ossl_detail::sha256_compute(static_cast<const uint8_t*>(data), count, md);
    if (size != nullptr) {
        *size = 32;
    }
    return 1;
}

inline int EVP_EncodeBlock(unsigned char* t, const unsigned char* f, int dlen) {
    static constexpr char kTable[] =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    if (t == nullptr) return -1;
    if (dlen <= 0) {
        t[0] = '\0';
        return 0;
    }
    int out_pos = 0;
    int i = 0;
    while (i + 3 <= dlen) {
        const uint32_t v = (static_cast<uint32_t>(f[i]) << 16) |
                           (static_cast<uint32_t>(f[i + 1]) << 8) |
                           static_cast<uint32_t>(f[i + 2]);
        t[out_pos++] = static_cast<unsigned char>(kTable[(v >> 18) & 0x3Fu]);
        t[out_pos++] = static_cast<unsigned char>(kTable[(v >> 12) & 0x3Fu]);
        t[out_pos++] = static_cast<unsigned char>(kTable[(v >> 6) & 0x3Fu]);
        t[out_pos++] = static_cast<unsigned char>(kTable[v & 0x3Fu]);
        i += 3;
    }
    const int rem = dlen - i;
    if (rem == 1) {
        const uint32_t v = static_cast<uint32_t>(f[i]) << 16;
        t[out_pos++] = static_cast<unsigned char>(kTable[(v >> 18) & 0x3Fu]);
        t[out_pos++] = static_cast<unsigned char>(kTable[(v >> 12) & 0x3Fu]);
        t[out_pos++] = '=';
        t[out_pos++] = '=';
    } else if (rem == 2) {
        const uint32_t v = (static_cast<uint32_t>(f[i]) << 16) |
                           (static_cast<uint32_t>(f[i + 1]) << 8);
        t[out_pos++] = static_cast<unsigned char>(kTable[(v >> 18) & 0x3Fu]);
        t[out_pos++] = static_cast<unsigned char>(kTable[(v >> 12) & 0x3Fu]);
        t[out_pos++] = static_cast<unsigned char>(kTable[(v >> 6) & 0x3Fu]);
        t[out_pos++] = '=';
    }
    t[out_pos] = '\0';
    return out_pos;
}

inline int EVP_DecodeBlock(unsigned char* t, const unsigned char* f, int n) {
    if (t == nullptr || f == nullptr || n < 0) return -1;
    while (n > 0 && (f[0] == ' ' || f[0] == '\t' || f[0] == '\r' || f[0] == '\n')) {
        ++f;
        --n;
    }
    while (n > 0 && (f[n - 1] == ' ' || f[n - 1] == '\t' || f[n - 1] == '\r' || f[n - 1] == '\n')) {
        --n;
    }
    if ((n % 4) != 0) return -1;
    if (n == 0) return 0;

    int out_pos = 0;
    for (int i = 0; i < n; i += 4) {
        const bool last = (i + 4 == n);
        const int v0 = studio_ossl_detail::b64_decode_val(f[i]);
        const int v1 = studio_ossl_detail::b64_decode_val(f[i + 1]);
        if (v0 < 0 || v1 < 0) return -1;

        int v2 = 0;
        int v3 = 0;
        if (f[i + 2] == '=') {
            if (!last || f[i + 3] != '=') return -1;
        } else if (f[i + 3] == '=') {
            v2 = studio_ossl_detail::b64_decode_val(f[i + 2]);
            if (!last || v2 < 0) return -1;
        } else {
            v2 = studio_ossl_detail::b64_decode_val(f[i + 2]);
            v3 = studio_ossl_detail::b64_decode_val(f[i + 3]);
            if (v2 < 0 || v3 < 0) return -1;
        }

        const uint32_t triple = (static_cast<uint32_t>(v0) << 18) |
                                (static_cast<uint32_t>(v1) << 12) |
                                (static_cast<uint32_t>(v2) << 6) |
                                static_cast<uint32_t>(v3);
        t[out_pos++] = static_cast<unsigned char>((triple >> 16) & 0xFFu);
        t[out_pos++] = static_cast<unsigned char>((triple >> 8) & 0xFFu);
        t[out_pos++] = static_cast<unsigned char>(triple & 0xFFu);
    }
    return out_pos;
}

inline unsigned char* HMAC(const EVP_MD* evp_md,
                           const void* key,
                           int key_len,
                           const unsigned char* d,
                           size_t n,
                           unsigned char* md,
                           unsigned int* md_len) {
    if (evp_md == nullptr || evp_md->md_size != 32 || key_len < 0) {
        return nullptr;
    }
    static thread_local unsigned char s_static_md[EVP_MAX_MD_SIZE];
    unsigned char* out = (md != nullptr) ? md : s_static_md;

    uint8_t key_block[64]{};
    const auto* key_bytes = static_cast<const uint8_t*>(key);
    if (key_len > 64) {
        studio_ossl_detail::sha256_compute(key_bytes, static_cast<size_t>(key_len), key_block);
    } else if (key_len > 0 && key_bytes != nullptr) {
        std::memcpy(key_block, key_bytes, static_cast<size_t>(key_len));
    }

    std::vector<uint8_t> inner(64 + n);
    for (size_t i = 0; i < 64; ++i) {
        inner[i] = static_cast<uint8_t>(key_block[i] ^ 0x36u);
    }
    if (n > 0 && d != nullptr) {
        std::memcpy(inner.data() + 64, d, n);
    }
    uint8_t inner_hash[32]{};
    studio_ossl_detail::sha256_compute(inner.data(), inner.size(), inner_hash);

    uint8_t outer[96]{};
    for (size_t i = 0; i < 64; ++i) {
        outer[i] = static_cast<uint8_t>(key_block[i] ^ 0x5Cu);
    }
    std::memcpy(outer + 64, inner_hash, 32);
    studio_ossl_detail::sha256_compute(outer, sizeof(outer), out);

    if (md_len != nullptr) {
        *md_len = 32;
    }
    return out;
}

inline int CRYPTO_memcmp(const void* in_a, const void* in_b, size_t len) {
    const volatile unsigned char* a = static_cast<const volatile unsigned char*>(in_a);
    const volatile unsigned char* b = static_cast<const volatile unsigned char*>(in_b);
    unsigned char diff = 0;
    for (size_t i = 0; i < len; ++i) {
        diff |= static_cast<unsigned char>(a[i] ^ b[i]);
    }
    return static_cast<int>(diff);
}
