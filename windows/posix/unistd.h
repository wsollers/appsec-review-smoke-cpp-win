// Windows stand-in for the POSIX <unistd.h> calls used by src/.
#pragma once

#include <process.h>
#include <setjmp.h>
#include <stddef.h>
#include <stdlib.h>

typedef long long ssize_t;
typedef int pid_t;

// C++ linkage keeps these apart from the C runtime's own read() and close(), which zlib uses.
int close(int fd);
ssize_t read(int fd, void *buffer, size_t count);
int execv(const char *path, char *const argv[]);

// Windows has no fork(). As with vfork(), the caller first runs on as the child; execv() or _exit()
// ends that part, and fork() then returns a second time with the child's process id.
jmp_buf *posix_fork_frame();
pid_t posix_fork_result();
[[noreturn]] void posix_exit(int status);
#define fork() (setjmp(*posix_fork_frame()) == 0 ? (pid_t)0 : posix_fork_result())
#define _exit(status) posix_exit(status)
