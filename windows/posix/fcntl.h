// Windows stand-in for the POSIX <fcntl.h> calls used by src/.
#pragma once

#include <../ucrt/fcntl.h>

#define O_RDONLY _O_RDONLY
#define O_CLOEXEC 0x00100000
#define O_DIRECTORY 0x00200000
#define O_NOFOLLOW 0x00400000

// C++ linkage keeps these apart from the C runtime's own open(), which zlib uses.
int open(const char *path, int flags);
int openat(int dir_fd, const char *path, int flags);
