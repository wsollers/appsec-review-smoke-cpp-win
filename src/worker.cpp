// Session audit line formatting and process RSS telemetry helper.
#include "worker.h"

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "cache.h"

int emit_session_audit(const Session *session, int status_code, char *out, size_t out_cap) {
  if (session == nullptr || out == nullptr || out_cap == 0) {
    return -1;
  }
  const char *tag = session->audit_tag[0] != '\0' ? session->audit_tag : "none";
  char tmpl[96];
  snprintf(tmpl, sizeof(tmpl), "audit[%s] code=%%d\n", tag);
  return snprintf(out, out_cap, tmpl, status_code);
}

long sample_pid_rss(const char *pid_arg, char *out, size_t out_cap) {
  if (pid_arg == nullptr || out == nullptr || out_cap == 0) {
    return -1;
  }
  errno = 0;
  char *end = nullptr;
  long pid = strtol(pid_arg, &end, 10);
  if (errno != 0 || end == pid_arg || *end != '\0' || pid <= 0 || pid > 4194304L) {
    return -1;
  }
  char cmd[64];
  snprintf(cmd, sizeof(cmd), "/bin/ps -o rss= -p %ld", pid);
  FILE *pipe = popen(cmd, "r");
  if (pipe == nullptr) {
    return -1;
  }
  size_t n = fread(out, 1, out_cap - 1, pipe);
  out[n] = '\0';
  int rc = pclose(pipe);
  return rc == 0 ? (long)n : -1;
}
