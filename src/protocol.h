// Binary frame assembly, trailer trimming, and wire header serialization.
#pragma once

#include <cstddef>
#include <cstdint>

class StreamAssembler {
 public:
  StreamAssembler();
  ~StreamAssembler();

  StreamAssembler(const StreamAssembler &) = delete;
  StreamAssembler &operator=(const StreamAssembler &) = delete;

  bool begin_frame(uint32_t stream_id);
  bool append_segment(const unsigned char *seg, size_t seg_len);
  uint32_t finalize_frame();
  const unsigned char *data() const { return buf_; }
  size_t size() const { return len_; }

 private:
  unsigned char *buf_;
  size_t cap_;
  size_t len_;
  unsigned char *checksum_slot_;
};

int strip_frame_padding(const unsigned char *frame, size_t frame_len,
                        unsigned char *out, size_t out_cap);

size_t format_wire_headers(const char *raw_list, char *out, size_t out_cap);
