// Windows implementations of the POSIX calls declared in this folder.
#include <atomic>
#include <cerrno>
#include <climits>
#include <cstdint>
#include <cstring>
#include <map>
#include <mutex>
#include <string>

// The POSIX prototypes of these two differ from Winsock's.
#define recv winsock_recv
#define send winsock_send
#include <winsock2.h>
#undef recv
#undef send
#include <windows.h>
#include <winternl.h>
#include <io.h>

#include <fcntl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

namespace {

// The one connection that these programs serve.
std::atomic<SOCKET> g_socket{INVALID_SOCKET};

// Matches a Linux process: sockets work without setup, stdout is not translated, printf accepts every
// C conversion, and the connection closes normally at exit, where Windows would reset it.
struct Startup {
  Startup() {
    WSADATA data;
    WSAStartup(MAKEWORD(2, 2), &data);
    _setmode(_fileno(stdout), _O_BINARY);
    _set_printf_count_output(1);
  }
  ~Startup() { closesocket(g_socket); }
} g_startup;

int fail(int error) {
  errno = error;
  return -1;
}

int fail_windows(DWORD error) {
  switch (error) {
    case ERROR_FILE_NOT_FOUND:
    case ERROR_PATH_NOT_FOUND:
    case ERROR_INVALID_NAME:
    case ERROR_BAD_PATHNAME:
    case ERROR_FILENAME_EXCED_RANGE:
      return fail(ENOENT);
    case ERROR_ACCESS_DENIED:
    case ERROR_SHARING_VIOLATION:
      return fail(EACCES);
    case ERROR_CANT_RESOLVE_FILENAME:
      return fail(ELOOP);
    default:
      return fail(EINVAL);
  }
}

// '\' and ':' are ordinary file name characters on Linux, and NUL, CON and so on are ordinary names.
// Windows can't store such names, so they are reported as missing.
bool representable(const char *path) {
  if (path[0] == '\0' || strncmp(path, "//", 2) == 0 || strpbrk(path, "\\:") != nullptr) {
    return false;
  }
  char full[PATH_MAX];
  DWORD length = GetFullPathNameA(path, sizeof(full), full, nullptr);
  return length > 0 && length < sizeof(full) && strncmp(full, "\\\\.\\", 4) != 0;
}

HANDLE open_path(const char *path, DWORD access, bool follow, bool inherit) {
  SECURITY_ATTRIBUTES security = {sizeof(security), nullptr, inherit};
  DWORD flags = FILE_FLAG_BACKUP_SEMANTICS | (follow ? 0 : FILE_FLAG_OPEN_REPARSE_POINT);
  return CreateFileA(path, access, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, &security,
                     OPEN_EXISTING, flags, nullptr);
}

bool describe(HANDLE file, struct stat *out) {
  *out = {};
  DWORD type = GetFileType(file);
  if (type != FILE_TYPE_DISK) {
    out->st_mode = type == FILE_TYPE_PIPE ? S_IFIFO : S_IFCHR;
    return type != FILE_TYPE_UNKNOWN;
  }
  BY_HANDLE_FILE_INFORMATION info;
  if (!GetFileInformationByHandle(file, &info)) {
    return false;
  }
  out->st_mode = (info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0 ? S_IFDIR : S_IFREG;
  out->st_size = (long long)(((uint64_t)info.nFileSizeHigh << 32) | info.nFileSizeLow);
  if ((info.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0) {
    FILE_ATTRIBUTE_TAG_INFO tag;
    if (!GetFileInformationByHandleEx(file, FileAttributeTagInfo, &tag, sizeof(tag))) {
      return false;
    }
    if (tag.ReparseTag == IO_REPARSE_TAG_SYMLINK || tag.ReparseTag == IO_REPARSE_TAG_MOUNT_POINT) {
      out->st_mode = S_IFLNK;
    }
  }
  return true;
}

// Applies the open() flags that depend on the file's type, then wraps the handle in a descriptor.
int finish_open(HANDLE file, int flags) {
  struct stat info;
  int error = 0;
  if (!describe(file, &info)) {
    error = EACCES;
  } else if ((flags & O_NOFOLLOW) != 0 && S_ISLNK(info.st_mode)) {
    error = ELOOP;
  } else if ((flags & O_DIRECTORY) != 0 && !S_ISDIR(info.st_mode)) {
    error = ENOTDIR;
  }
  if (error != 0) {
    CloseHandle(file);
    return fail(error);
  }
  int inherit = (flags & O_CLOEXEC) != 0 ? _O_NOINHERIT : 0;
  int fd = _open_osfhandle((intptr_t)file, _O_RDONLY | _O_BINARY | inherit);
  if (fd < 0) {
    CloseHandle(file);
  }
  return fd;
}

bool supported_open(int flags) {
  return (flags & ~(O_CLOEXEC | O_DIRECTORY | O_NOFOLLOW)) == O_RDONLY;
}

struct Child {
  HANDLE process;
  int status;
};

std::mutex g_children_mutex;
std::map<pid_t, Child> g_children;
pid_t g_next_unstarted = 0x40000000;

thread_local jmp_buf t_fork_frame;
thread_local bool t_in_child = false;
thread_local pid_t t_fork_result = -1;

pid_t remember_child(HANDLE process, DWORD process_id, int status) {
  std::lock_guard<std::mutex> lock(g_children_mutex);
  pid_t pid = process != nullptr ? (pid_t)process_id : g_next_unstarted++;
  g_children[pid] = {process, status};
  return pid;
}

[[noreturn]] void return_to_parent(pid_t pid) {
  t_in_child = false;
  t_fork_result = pid;
  longjmp(t_fork_frame, 1);
}

// Quotes one argument the way the C runtime of the started program splits its command line.
void append_argument(std::string *line, const char *argument) {
  if (!line->empty()) {
    *line += ' ';
  }
  *line += '"';
  size_t backslashes = 0;
  for (const char *p = argument; *p != '\0'; ++p) {
    if (*p == '\\') {
      ++backslashes;
      continue;
    }
    line->append(*p == '"' ? backslashes * 2 + 1 : backslashes, '\\');
    backslashes = 0;
    *line += *p;
  }
  line->append(backslashes * 2, '\\');
  *line += '"';
}

pid_t start_process(const char *path, char *const argv[]) {
  if (!representable(path)) {
    return fail(ENOENT);
  }
  std::string program = path;
  if (GetFileAttributesA(program.c_str()) == INVALID_FILE_ATTRIBUTES) {
    program += ".exe";
  }
  std::string line;
  for (size_t i = 0; argv[i] != nullptr; ++i) {
    append_argument(&line, argv[i]);
  }
  STARTUPINFOA startup = {};
  startup.cb = sizeof(startup);
  startup.dwFlags = STARTF_USESTDHANDLES;
  startup.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
  startup.hStdOutput = GetStdHandle(STD_OUTPUT_HANDLE);
  startup.hStdError = GetStdHandle(STD_ERROR_HANDLE);
  PROCESS_INFORMATION process;
  if (!CreateProcessA(program.c_str(), &line[0], nullptr, nullptr, TRUE, 0, nullptr, nullptr, &startup,
                      &process)) {
    return fail_windows(GetLastError());
  }
  CloseHandle(process.hThread);
  return remember_child(process.hProcess, process.dwProcessId, 0);
}

// Windows exit codes have 32 bits. One that doesn't fit in a wait status counts as abnormal, so that
// a failure never reads as 0.
int wait_status(DWORD code) {
  if (code <= 0xff) {
    return (int)(code << 8);
  }
  return code == (DWORD)EXCEPTION_ACCESS_VIOLATION ? 11 : 6;
}

SOCKET socket_handle(int sock) {
  return sock == 0 ? (SOCKET)GetStdHandle(STD_INPUT_HANDLE) : (SOCKET)(unsigned)sock;
}

ssize_t fail_socket() {
  int error = WSAGetLastError();
  return fail(error == WSAENOTSOCK ? ENOTSOCK : error == WSAECONNRESET ? ECONNRESET : EIO);
}

ULONG buffer_length(size_t length) {
  return length > INT_MAX ? INT_MAX : (ULONG)length;
}

}  // namespace

int open(const char *path, int flags) {
  if (!supported_open(flags)) {
    return fail(EINVAL);
  }
  if (!representable(path)) {
    return fail(ENOENT);
  }
  HANDLE file = open_path(path, GENERIC_READ, (flags & O_NOFOLLOW) == 0, (flags & O_CLOEXEC) == 0);
  return file == INVALID_HANDLE_VALUE ? fail_windows(GetLastError()) : finish_open(file, flags);
}

int openat(int dir_fd, const char *path, int flags) {
  if (path[0] == '/') {
    return open(path, flags);
  }
  if (!supported_open(flags)) {
    return fail(EINVAL);
  }
  if (!representable(path)) {
    return fail(ENOENT);
  }
  HANDLE directory = (HANDLE)_get_osfhandle(dir_fd);
  if (directory == INVALID_HANDLE_VALUE) {
    return fail(EBADF);
  }
  wchar_t name[PATH_MAX];
  int length = MultiByteToWideChar(CP_ACP, 0, path, -1, name, PATH_MAX);
  if (length <= 0) {
    return fail(ENOENT);
  }
  for (int i = 0; i < length; ++i) {
    if (name[i] == L'/') name[i] = L'\\';
  }
  UNICODE_STRING unicode;
  unicode.Buffer = name;
  unicode.Length = (USHORT)((length - 1) * sizeof(wchar_t));
  unicode.MaximumLength = (USHORT)(length * sizeof(wchar_t));
  OBJECT_ATTRIBUTES attributes;
  InitializeObjectAttributes(&attributes, &unicode,
                             OBJ_CASE_INSENSITIVE | ((flags & O_CLOEXEC) != 0 ? 0 : OBJ_INHERIT),
                             directory, nullptr);
  IO_STATUS_BLOCK io;
  HANDLE file = nullptr;
  NTSTATUS status = NtCreateFile(
      &file, GENERIC_READ | SYNCHRONIZE, &attributes, &io, nullptr, 0,
      FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, FILE_OPEN,
      FILE_SYNCHRONOUS_IO_NONALERT | ((flags & O_NOFOLLOW) != 0 ? FILE_OPEN_REPARSE_POINT : 0), nullptr, 0);
  return NT_SUCCESS(status) ? finish_open(file, flags) : fail_windows(RtlNtStatusToDosError(status));
}

int close(int fd) {
  return _close(fd);
}

ssize_t read(int fd, void *buffer, size_t count) {
  return _read(fd, buffer, buffer_length(count));
}

int fstat(int fd, struct stat *out) {
  HANDLE file = (HANDLE)_get_osfhandle(fd);
  if (file == INVALID_HANDLE_VALUE) {
    return fail(EBADF);
  }
  return describe(file, out) ? 0 : fail_windows(GetLastError());
}

int lstat(const char *path, struct stat *out) {
  if (!representable(path)) {
    return fail(ENOENT);
  }
  HANDLE file = open_path(path, FILE_READ_ATTRIBUTES, false, false);
  if (file == INVALID_HANDLE_VALUE) {
    return fail_windows(GetLastError());
  }
  bool described = describe(file, out);
  DWORD error = GetLastError();
  CloseHandle(file);
  return described ? 0 : fail_windows(error);
}

jmp_buf *posix_fork_frame() {
  t_in_child = true;
  return &t_fork_frame;
}

pid_t posix_fork_result() {
  return t_fork_result;
}

int execv(const char *path, char *const argv[]) {
  pid_t pid = start_process(path, argv);
  if (pid < 0) {
    return -1;
  }
  if (!t_in_child) {
    int status = 0;
    waitpid(pid, &status, 0);
    _Exit(WIFEXITED(status) ? WEXITSTATUS(status) : 128 + (status & 0x7f));
  }
  return_to_parent(pid);
}

void posix_exit(int status) {
  if (!t_in_child) {
    _Exit(status);
  }
  return_to_parent(remember_child(nullptr, 0, (status & 0xff) << 8));
}

pid_t waitpid(pid_t pid, int *status, int options) {
  if (options != 0) {
    return fail(EINVAL);
  }
  Child child;
  {
    std::lock_guard<std::mutex> lock(g_children_mutex);
    auto found = g_children.find(pid);
    if (found == g_children.end()) {
      return fail(ECHILD);
    }
    child = found->second;
    g_children.erase(found);
  }
  if (child.process != nullptr) {
    DWORD code = 0;
    bool finished = WaitForSingleObject(child.process, INFINITE) == WAIT_OBJECT_0 &&
                    GetExitCodeProcess(child.process, &code);
    CloseHandle(child.process);
    if (!finished) {
      return fail(ECHILD);
    }
    child.status = wait_status(code);
  }
  if (status != nullptr) {
    *status = child.status;
  }
  return pid;
}

ssize_t recv(int sock, void *buffer, size_t length, int flags) {
  WSABUF part = {buffer_length(length), (char *)buffer};
  DWORD received = 0;
  DWORD options = (DWORD)flags;
  g_socket = socket_handle(sock);
  return WSARecv(socket_handle(sock), &part, 1, &received, &options, nullptr, nullptr) == 0
             ? (ssize_t)received
             : fail_socket();
}

ssize_t send(int sock, const void *buffer, size_t length, int flags) {
  WSABUF part = {buffer_length(length), (char *)buffer};
  DWORD sent = 0;
  return WSASend(socket_handle(sock), &part, 1, &sent, (DWORD)flags, nullptr, nullptr) == 0 ? (ssize_t)sent
                                                                                            : fail_socket();
}

// The command goes to cmd.exe, which reads '/' in a program path as the start of an option.
extern "C" FILE *popen(const char *command, const char *type) {
  std::string line = command;
  for (size_t i = 0; i < line.size() && line[i] != ' '; ++i) {
    if (line[i] == '/') line[i] = '\\';
  }
  return _popen(line.c_str(), type[0] == 'w' ? "wb" : "rb");
}

extern "C" int pclose(FILE *stream) {
  int code = _pclose(stream);
  return code == -1 ? -1 : wait_status((DWORD)code);
}

extern "C" char *realpath(const char *path, char *resolved) {
  if (!representable(path)) {
    fail(ENOENT);
    return nullptr;
  }
  HANDLE file = open_path(path, FILE_READ_ATTRIBUTES, true, false);
  if (file == INVALID_HANDLE_VALUE) {
    fail_windows(GetLastError());
    return nullptr;
  }
  char final_path[PATH_MAX];
  DWORD length = GetFinalPathNameByHandleA(file, final_path, sizeof(final_path), FILE_NAME_NORMALIZED);
  CloseHandle(file);
  if (length == 0 || length >= sizeof(final_path)) {
    fail(ENAMETOOLONG);
    return nullptr;
  }
  for (char *p = final_path; *p != '\0'; ++p) {
    if (*p == '\\') *p = '/';
  }
  // "//?/D:/dir/file" becomes "/dir/file" on the current drive, as every other path here is written.
  const char *start = final_path;
  if (strncmp(start, "//?/", 4) == 0) {
    start += 4;
  }
  char current[PATH_MAX];
  if (GetCurrentDirectoryA(sizeof(current), current) > 0 && start[1] == ':' && current[1] == ':' &&
      toupper((unsigned char)start[0]) == toupper((unsigned char)current[0])) {
    start += 2;
  }
  if (resolved == nullptr) {
    return _strdup(start);
  }
  memcpy(resolved, start, strlen(start) + 1);
  return resolved;
}
