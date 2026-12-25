// Windows stand-in for the POSIX <sys/socket.h> calls used by src/. As on Linux, a socket is an int
// and 0 is the process's standard input.
#pragma once

#include <stddef.h>

typedef long long ssize_t;

ssize_t recv(int sock, void *buffer, size_t length, int flags);
ssize_t send(int sock, const void *buffer, size_t length, int flags);
