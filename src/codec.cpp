// Structured envelope, filter, metadata, and compressed block codecs.
#include "codec.h"

#include <cstdlib>
#include <cstring>
#include <string>

#include <cJSON.h>
#include <zlib.h>

#include "util.h"

namespace {

struct JsonDocGuard {
  cJSON *root;
  ~JsonDocGuard() {
    if (root != nullptr) {
      cJSON_Delete(root);
    }
  }
};

struct TypedPredicate {
  enum Kind { kNumeric, kPrefix } kind;
  union {
    uint64_t number;
    const char *prefix;
  } value;
};

int hex_nibble(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return 10 + (c - 'a');
  if (c >= 'A' && c <= 'F') return 10 + (c - 'A');
  return -1;
}

}  // namespace

RouteEnvelope parse_route_envelope(const char *json_text, size_t len) {
  RouteEnvelope env{{}, {}, 0, false};
  if (json_text == nullptr || len == 0) {
    return env;
  }
  JsonDocGuard doc{cJSON_ParseWithLength(json_text, len)};
  if (doc.root == nullptr) {
    return env;
  }
  const cJSON *target = cJSON_GetObjectItemCaseSensitive(doc.root, "target");
  const cJSON *cluster = cJSON_GetObjectItemCaseSensitive(doc.root, "cluster");
  const cJSON *prio = cJSON_GetObjectItemCaseSensitive(doc.root, "priority");
  if (!cJSON_IsString(target) || target->valuestring == nullptr ||
      !cJSON_IsString(cluster) || cluster->valuestring == nullptr) {
    return env;
  }
  env.target = target->valuestring;
  env.cluster = cluster->valuestring;
  env.priority = cJSON_IsNumber(prio) ? prio->valueint : 1;
  env.ok = true;
  return env;
}

bool read_correlation_id(const char *json_text, char *out_buf, size_t out_cap) {
  if (json_text == nullptr || out_buf == nullptr || out_cap == 0) {
    return false;
  }
  cJSON *root = cJSON_Parse(json_text);
  if (root == nullptr) {
    return false;
  }
  const cJSON *cid = cJSON_GetObjectItemCaseSensitive(root, "cid");
  std::string owned;
  if (cJSON_IsString(cid) && cid->valuestring != nullptr) {
    owned.assign(cid->valuestring);
  }
  cJSON_Delete(root);
  if (owned.empty() || owned.size() >= out_cap) {
    return false;
  }
  memcpy(out_buf, owned.data(), owned.size());
  out_buf[owned.size()] = '\0';
  return true;
}

int unpack_frame_meta(const unsigned char *pkt, size_t pkt_len, char *meta_out) {
  if (pkt == nullptr || meta_out == nullptr || pkt_len < 4) {
    return -1;
  }
  int16_t meta_len = (int16_t)(((uint16_t)pkt[0] << 8) | (uint16_t)pkt[1]);
  if (meta_len > 128 || (int)pkt_len - 2 < (int)meta_len) {
    return -1;
  }
  memcpy(meta_out, pkt + 2, (size_t)meta_len);
  return (int)meta_len;
}

int inflate_frame_block(const unsigned char *src, size_t src_len, unsigned long *actual_out) {
  if (src == nullptr || actual_out == nullptr || src_len < 5) {
    return -1;
  }
  uint32_t expected_len = ((uint32_t)src[0] << 24) | ((uint32_t)src[1] << 16) |
                          ((uint32_t)src[2] << 8) | (uint32_t)src[3];
  if (expected_len == 0 || expected_len > 0x3fffffffU) {
    return -1;
  }
  unsigned char *buf = (unsigned char *)malloc(expected_len);
  if (buf == nullptr) {
    return -1;
  }
  uLongf dest_len = (uLongf)expected_len;
  int rc = uncompress(buf, &dest_len, src + 4, (uLong)(src_len - 4));
  *actual_out = rc == Z_OK ? (unsigned long)dest_len : 0UL;
  free(buf);
  return rc == Z_OK ? 0 : -1;
}

bool evaluate_json_filter(const char *json_text, const char *candidate) {
  if (json_text == nullptr || candidate == nullptr) {
    return false;
  }
  JsonDocGuard doc{cJSON_Parse(json_text)};
  if (doc.root == nullptr) {
    return false;
  }
  const cJSON *mode = cJSON_GetObjectItemCaseSensitive(doc.root, "mode");
  const cJSON *match = cJSON_GetObjectItemCaseSensitive(doc.root, "match");
  if (!cJSON_IsString(mode) || mode->valuestring == nullptr || match == nullptr) {
    return false;
  }
  TypedPredicate pred{};
  pred.kind = strcmp(mode->valuestring, "prefix") == 0 ? TypedPredicate::kPrefix
                                                       : TypedPredicate::kNumeric;
  if (cJSON_IsNumber(match)) {
    pred.value.number = (uint64_t)match->valuedouble;
  } else if (cJSON_IsString(match) && match->valuestring != nullptr) {
    pred.value.prefix = match->valuestring;
  } else {
    return false;
  }
  if (pred.kind == TypedPredicate::kPrefix) {
    return strncmp(candidate, pred.value.prefix, strlen(pred.value.prefix)) == 0;
  }
  return (uint64_t)strlen(candidate) == pred.value.number;
}

unsigned char *decode_tile_block(const unsigned char *data, size_t data_len) {
  if (data == nullptr || data_len < 6) {
    return nullptr;
  }
  unsigned cols = ((unsigned)data[0] << 8) | (unsigned)data[1];
  unsigned rows = ((unsigned)data[2] << 8) | (unsigned)data[3];
  unsigned stride = ((unsigned)data[4] << 8) | (unsigned)data[5];
  size_t total = 0;
  if (checked_tile_bytes(cols, rows, stride, &total) != 0 || total != data_len - 6) {
    return nullptr;
  }
  unsigned char *grid = (unsigned char *)malloc(total);
  if (grid == nullptr) {
    return nullptr;
  }
  memcpy(grid, data + 6, data_len - 6);
  return grid;
}

size_t decode_percent_escapes(const char *src, char *dst, size_t dst_cap) {
  if (src == nullptr || dst == nullptr || dst_cap == 0) {
    return 0;
  }
  size_t out = 0;
  for (size_t i = 0; src[i] != '\0' && out + 1 < dst_cap; ++i) {
    if (src[i] == '%' && src[i + 1] != '\0' && src[i + 2] != '\0') {
      int hi = hex_nibble(src[i + 1]);
      int lo = hex_nibble(src[i + 2]);
      if (hi >= 0 && lo >= 0) {
        dst[out++] = (char)((hi << 4) | lo);
        i += 2;
        continue;
      }
    }
    dst[out++] = src[i];
  }
  dst[out] = '\0';
  return out;
}
