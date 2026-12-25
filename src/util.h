// Low-level C framing, checked arithmetic, and header helpers.
#pragma once

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

struct frame {
  char data[64];
  char tag[4];
  size_t used;
};

void frame_reset(struct frame *f);
int frame_fill(struct frame *f, const char *src, size_t n);
void frame_tag(struct frame *f, unsigned value);
void legacy_copy(char *dst, const char *src, size_t len);
void maintenance_sync(void);

int checked_tile_bytes(unsigned cols, unsigned rows, unsigned stride, size_t *out);
int valid_flat_name(const char *name);
char *format_kv_header(const char *key, const char *val);

#ifdef __cplusplus
}
#endif
