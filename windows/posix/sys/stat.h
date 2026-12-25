// Windows stand-in for the POSIX <sys/stat.h> calls used by src/.
#pragma once

#include <../ucrt/sys/stat.h>

#define S_IFMT 0170000
#define S_IFLNK 0120000
#define S_IFREG 0100000
#define S_IFDIR 0040000
#define S_IFCHR 0020000
#define S_IFIFO 0010000
#define S_ISLNK(mode) (((mode) & S_IFMT) == S_IFLNK)
#define S_ISREG(mode) (((mode) & S_IFMT) == S_IFREG)
#define S_ISDIR(mode) (((mode) & S_IFMT) == S_IFDIR)

struct stat {
  unsigned st_mode;
  long long st_size;
};

int fstat(int fd, struct stat *out);
int lstat(const char *path, struct stat *out);
