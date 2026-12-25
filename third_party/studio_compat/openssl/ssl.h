#pragma once

#include <cstdint>
#include <string>

#define SSL3_VERSION 0x0300
#define TLS1_VERSION 0x0301
#define TLS1_1_VERSION 0x0302
#define TLS1_2_VERSION 0x0303
#define TLS1_3_VERSION 0x0304

#define SSL_OP_NO_SSLv3 0x02000000UL
#define SSL_OP_NO_TLSv1 0x04000000UL
#define SSL_OP_NO_TLSv1_1 0x10000000UL

struct ssl_ctx_st {
    int min_proto_version = TLS1_2_VERSION;
    unsigned long options = SSL_OP_NO_SSLv3 | SSL_OP_NO_TLSv1 | SSL_OP_NO_TLSv1_1;
    std::string cipher_list = "HIGH:!aNULL:!MD5";
    std::string cert_path;
    std::string key_path;
};

using SSL_CTX = ssl_ctx_st;

inline long SSL_CTX_set_min_proto_version(SSL_CTX* ctx, int version) {
    if (ctx == nullptr) return 0;
    ctx->min_proto_version = version;
    return 1;
}

inline unsigned long SSL_CTX_clear_options(SSL_CTX* ctx, unsigned long op) {
    if (ctx == nullptr) return 0;
    ctx->options &= ~op;
    return ctx->options;
}

inline int SSL_CTX_set_cipher_list(SSL_CTX* ctx, const char* str) {
    if (ctx == nullptr || str == nullptr) return 0;
    ctx->cipher_list = str;
    return 1;
}
