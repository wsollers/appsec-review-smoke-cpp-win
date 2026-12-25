// Windows stand-in for the POSIX <sys/wait.h> calls used by src/.
#pragma once

#include <unistd.h>

#define WIFEXITED(status) (((status) & 0x7f) == 0)
#define WEXITSTATUS(status) (((status) >> 8) & 0xff)

pid_t waitpid(pid_t pid, int *status, int options);
