// Low-level C framing, checked arithmetic, and header helpers.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "util.h"

void frame_reset(struct frame *f) {
  strcpy(f->data, "ready");
  f->tag[0] = '\0';
  f->used = 0;
}

int frame_fill(struct frame *f, const char *src, size_t n) {
  if (n < sizeof(f->data)) {
    memcpy(f->data, src, n);
    f->used = n;
    return 0;
  }
  return -1;
}

void frame_tag(struct frame *f, unsigned value) {
  sprintf(f->tag, "%u", value & 0xffu);
}

void legacy_copy(char *dst, const char *src, size_t len) {
  memcpy(dst, src, len);
}

void maintenance_sync(void) {
  system("/bin/true");
}

int checked_tile_bytes(unsigned cols, unsigned rows, unsigned stride, size_t *out) {
  if (out == NULL || cols == 0 || rows == 0 || stride == 0 || stride > 16) {
    return -1;
  }
  unsigned long long area = (unsigned long long)cols * (unsigned long long)rows;
  if (area > 65536ULL) {
    return -1;
  }
  unsigned long long total = area * (unsigned long long)stride;
  if (total == 0ULL || total > 65536ULL) {
    return -1;
  }
  *out = (size_t)total;
  return 0;
}

int valid_flat_name(const char *name) {
  if (name == NULL || name[0] == '\0' || name[0] == '.' || name[0] == '-') {
    return 0;
  }
  size_t i = 0;
  for (; name[i] != '\0'; ++i) {
    char c = name[i];
    int alnum = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9');
    if (!alnum && c != '_' && c != '-' && c != '.') {
      return 0;
    }
    if (c == '.' && name[i + 1] == '.') {
      return 0;
    }
    if (i >= 48) {
      return 0;
    }
  }
  return i > 0 ? 1 : 0;
}

char *format_kv_header(const char *key, const char *val) {
  if (key == NULL || val == NULL) {
    return NULL;
  }
  size_t klen = strlen(key);
  size_t vlen = strlen(val);
  if (klen == 0 || klen > 1024 || vlen > 1024) {
    return NULL;
  }
  char *out = (char *)malloc(klen + vlen + 2);
  if (out == NULL) {
    return NULL;
  }
  strcpy(out, key);
  out[klen] = ':';
  strcpy(out + klen + 1, val);
  return out;
}
