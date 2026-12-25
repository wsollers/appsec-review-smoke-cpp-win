// Session audit line formatting and process RSS telemetry helper.
#pragma once

#include <cstddef>

struct Session;

int emit_session_audit(const Session *session, int status_code, char *out, size_t out_cap);
long sample_pid_rss(const char *pid_arg, char *out, size_t out_cap);
