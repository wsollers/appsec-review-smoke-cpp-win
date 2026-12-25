// Forced include for src/: declarations that glibc's <limits.h>, <stdio.h> and <stdlib.h> provide
// and the Windows C runtime does not.
#pragma once

#include <stdio.h>
#include <stdlib.h>

#ifndef PATH_MAX
#define PATH_MAX 4096
#endif

#ifdef __cplusplus
extern "C" {
#endif

FILE *popen(const char *command, const char *type);
int pclose(FILE *stream);
char *realpath(const char *path, char *resolved);

#ifdef __cplusplus
}
#endif
