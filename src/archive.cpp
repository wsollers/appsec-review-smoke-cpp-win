// Bundle entry reading, index loading, detached signature check, and stage snapshots.
#include "archive.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

#include "codec.h"
#include "util.h"

namespace {

const char *const kBundleRoot = "/var/lib/smoke/bundles";
const char *const kStageDir = "/var/tmp/smoke-stage";

bool collapse_lexical_dots(const char *rel, char *out, size_t out_cap) {
  if (rel == nullptr || rel[0] == '\0' || rel[0] == '/' || out_cap < 64) {
    return false;
  }
  const char *segs[32];
  size_t lens[32];
  size_t depth = 0;
  const char *p = rel;
  while (*p != '\0') {
    while (*p == '/') ++p;
    if (*p == '\0') break;
    const char *slash = strchr(p, '/');
    size_t slen = slash != nullptr ? (size_t)(slash - p) : strlen(p);
    if (slen == 1 && p[0] == '.') {
      // skip current-dir segment
    } else if (slen == 2 && p[0] == '.' && p[1] == '.') {
      if (depth == 0) return false;
      --depth;
    } else {
      if (depth >= 32) return false;
      segs[depth] = p;
      lens[depth] = slen;
      ++depth;
    }
    if (slash == nullptr) break;
    p = slash + 1;
  }
  int hdr = snprintf(out, out_cap, "%s", kBundleRoot);
  if (hdr < 0 || (size_t)hdr >= out_cap) return false;
  size_t pos = (size_t)hdr;
  for (size_t i = 0; i < depth; ++i) {
    if (pos + 1 + lens[i] >= out_cap) return false;
    out[pos++] = '/';
    memcpy(out + pos, segs[i], lens[i]);
    pos += lens[i];
  }
  out[pos] = '\0';
  return depth > 0;
}

bool allowed_key_token(const char *s) {
  if (s == nullptr || s[0] == '\0') return false;
  for (size_t i = 0; s[i] != '\0'; ++i) {
    char c = s[i];
    bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
              (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-' || c == '=';
    if (!ok || i >= 64) return false;
  }
  return true;
}

bool simple_snap_token(const char *s) {
  if (s == nullptr || s[0] == '\0' || s[0] == '.') return false;
  for (size_t i = 0; s[i] != '\0'; ++i) {
    char c = s[i];
    bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
              (c >= '0' && c <= '9') || c == '_' || c == '-';
    if (!ok || i >= 40) return false;
  }
  return true;
}

}  // namespace

long open_bundle_entry(const char *rel_entry, char *out, size_t out_cap) {
  char normalized[512];
  char decoded[512];
  if (out == nullptr || out_cap == 0 || !collapse_lexical_dots(rel_entry, normalized, sizeof(normalized))) {
    return -1;
  }
  size_t root_len = strlen(kBundleRoot);
  if (strncmp(normalized, kBundleRoot, root_len) != 0 || normalized[root_len] != '/') {
    return -1;
  }
  decode_percent_escapes(normalized, decoded, sizeof(decoded));
  int fd = open(decoded, O_RDONLY | O_CLOEXEC);
  if (fd < 0) {
    return -1;
  }
  ssize_t n = read(fd, out, out_cap);
  close(fd);
  return n >= 0 ? (long)n : -1;
}

long load_bundle_index(const char *bundle_id, char *out, size_t out_cap) {
  if (!valid_flat_name(bundle_id) || out == nullptr || out_cap == 0) {
    return -1;
  }
  char rel_name[64];
  int fn = snprintf(rel_name, sizeof(rel_name), "%s.idx", bundle_id);
  if (fn <= 0 || (size_t)fn >= sizeof(rel_name)) {
    return -1;
  }
  int dir_fd = open(kBundleRoot, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
  if (dir_fd < 0) {
    return -1;
  }
  int fd = openat(dir_fd, rel_name, O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
  close(dir_fd);
  if (fd < 0) {
    return -1;
  }
  struct stat st;
  if (fstat(fd, &st) != 0 || !S_ISREG(st.st_mode)) {
    close(fd);
    return -1;
  }
  ssize_t n = read(fd, out, out_cap);
  close(fd);
  return n >= 0 ? (long)n : -1;
}

int verify_bundle_signature(const char *key_selector) {
  if (!allowed_key_token(key_selector)) {
    return -1;
  }
  char selector_arg[72];
  snprintf(selector_arg, sizeof(selector_arg), "%s", key_selector);
  pid_t pid = fork();
  if (pid < 0) {
    return -1;
  }
  if (pid == 0) {
    char *const argv[] = {
        (char *)"/usr/bin/gpgv",
        (char *)"--keyring",
        (char *)"/etc/smoke/trusted.gpg",
        selector_arg,
        (char *)"/var/lib/smoke/bundles/manifest.sig",
        nullptr,
    };
    execv("/usr/bin/gpgv", argv);
    _exit(127);
  }
  int wstatus = 0;
  if (waitpid(pid, &wstatus, 0) < 0) {
    return -1;
  }
  return (WIFEXITED(wstatus) && WEXITSTATUS(wstatus) == 0) ? 0 : -1;
}

int write_stage_snapshot(const char *snap_name, const char *payload, size_t payload_len) {
  if (!simple_snap_token(snap_name) || payload == nullptr) {
    return -1;
  }
  char stage_path[256];
  snprintf(stage_path, sizeof(stage_path), "%s/%s.snap", kStageDir, snap_name);
  struct stat st;
  if (lstat(stage_path, &st) == 0) {
    if (S_ISLNK(st.st_mode) || !S_ISREG(st.st_mode)) {
      return -1;
    }
  }
  FILE *fp = fopen(stage_path, "wb");
  if (fp == nullptr) {
    return -1;
  }
  size_t written = fwrite(payload, 1, payload_len, fp);
  fclose(fp);
  return written == payload_len ? 0 : -1;
}
