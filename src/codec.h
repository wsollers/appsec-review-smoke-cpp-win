// Structured envelope, filter, metadata, and compressed block codecs.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>

struct RouteEnvelope {
  std::string_view target;
  std::string_view cluster;
  int priority;
  bool ok;
};

RouteEnvelope parse_route_envelope(const char *json_text, size_t len);
bool read_correlation_id(const char *json_text, char *out_buf, size_t out_cap);
int unpack_frame_meta(const unsigned char *pkt, size_t pkt_len, char *meta_out);
int inflate_frame_block(const unsigned char *src, size_t src_len, unsigned long *actual_out);
bool evaluate_json_filter(const char *json_text, const char *candidate);
unsigned char *decode_tile_block(const unsigned char *data, size_t data_len);
size_t decode_percent_escapes(const char *src, char *dst, size_t dst_cap);
