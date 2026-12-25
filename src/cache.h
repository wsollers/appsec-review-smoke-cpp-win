// Per-connection session state.
#pragma once

#include <cstddef>

struct Session {
  char name[32];
  unsigned hits;
  char *scratch;
  char audit_tag[48];
};

Session *session_open(const char *name);
bool session_touch(Session *session, const char *arg);
bool session_set_tag(Session *session, const char *tag);
bool session_rekey(Session *session, const char *seed, size_t seed_len);
void session_close(Session *session);
