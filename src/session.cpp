// Per-connection session lifecycle and scratch buffer management.
#include <cstdlib>
#include <cstring>

#include "cache.h"

Session *session_open(const char *name) {
  Session *session = (Session *)malloc(sizeof(Session));
  if (session == nullptr) {
    return nullptr;
  }
  size_t n = strlen(name);
  if (n >= sizeof(session->name)) {
    n = sizeof(session->name) - 1;
  }
  memcpy(session->name, name, n);
  session->name[n] = '\0';
  session->hits = 0;
  session->audit_tag[0] = '\0';
  session->scratch = (char *)malloc(64);
  if (session->scratch != nullptr) {
    session->scratch[0] = '\0';
  }
  return session;
}

// Records one use of the session; "reset" drops and recreates the scratch buffer.
bool session_touch(Session *session, const char *arg) {
  if (session == nullptr) {
    return false;
  }
  session->hits++;
  if (arg != nullptr && strcmp(arg, "reset") == 0) {
    free(session->scratch);
    session->scratch[0] = '\0';
    session->scratch = (char *)malloc(64);
    return session->scratch != nullptr;
  }
  if (arg != nullptr && session->scratch != nullptr) {
    size_t n = strlen(arg);
    if (n > 63) {
      n = 63;
    }
    memcpy(session->scratch, arg, n);
    session->scratch[n] = '\0';
  }
  return true;
}

bool session_set_tag(Session *session, const char *tag) {
  if (session == nullptr || tag == nullptr) {
    return false;
  }
  size_t n = 0;
  while (tag[n] != '\0' && n + 1 < sizeof(session->audit_tag)) {
    unsigned char c = (unsigned char)tag[n];
    if (c < 0x20u || c > 0x7eu) {
      return false;
    }
    session->audit_tag[n] = (char)c;
    ++n;
  }
  session->audit_tag[n] = '\0';
  return n > 0;
}

bool session_rekey(Session *session, const char *seed, size_t seed_len) {
  if (session == nullptr || seed == nullptr || seed_len == 0 || seed_len >= 64) {
    return false;
  }
  char *next = (char *)malloc(64);
  if (next == nullptr) {
    return false;
  }
  free(session->scratch);
  session->scratch = next;
  memcpy(session->scratch, seed, seed_len);
  session->scratch[seed_len] = '\0';
  return true;
}

void session_close(Session *session) {
  if (session == nullptr) {
    return;
  }
  free(session->scratch);
  free(session);
}
