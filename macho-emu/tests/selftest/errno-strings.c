// The texts of errno values, signal numbers and getaddrinfo errors. The expected strings are the output of macOS 26.
// Exit 0 when all checks pass, else 1; stderr names the first check that failed.
#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define CHECK(c)                                                     \
  do {                                                               \
    if (!(c)) {                                                      \
      fprintf(stderr, "errno-strings: line %d: %s\n", __LINE__, #c); \
      return 1;                                                      \
    }                                                                \
  } while (0)

#define SAME(got, want)                                                                                      \
  do {                                                                                                       \
    if (strcmp((got), (want))) {                                                                             \
      fprintf(stderr, "errno-strings: line %d: got [%s], want [%s]\n", __LINE__, (got), (want));             \
      return 1;                                                                                              \
    }                                                                                                        \
  } while (0)

static const char* const errs[] = {
    "Undefined error: 0",
    "Operation not permitted",
    "No such file or directory",
    "No such process",
    "Interrupted system call",
    "Input/output error",
    "Device not configured",
    "Argument list too long",
    "Exec format error",
    "Bad file descriptor",
    "No child processes",
    "Resource deadlock avoided",
    "Cannot allocate memory",
    "Permission denied",
    "Bad address",
    "Block device required",
    "Resource busy",
    "File exists",
    "Cross-device link",
    "Operation not supported by device",
    "Not a directory",
    "Is a directory",
    "Invalid argument",
    "Too many open files in system",
    "Too many open files",
    "Inappropriate ioctl for device",
    "Text file busy",
    "File too large",
    "No space left on device",
    "Illegal seek",
    "Read-only file system",
    "Too many links",
    "Broken pipe",
    "Numerical argument out of domain",
    "Result too large",
    "Resource temporarily unavailable",
    "Operation now in progress",
    "Operation already in progress",
    "Socket operation on non-socket",
    "Destination address required",
    "Message too long",
    "Protocol wrong type for socket",
    "Protocol not available",
    "Protocol not supported",
    "Socket type not supported",
    "Operation not supported",
    "Protocol family not supported",
    "Address family not supported by protocol family",
    "Address already in use",
    "Can't assign requested address",
    "Network is down",
    "Network is unreachable",
    "Network dropped connection on reset",
    "Software caused connection abort",
    "Connection reset by peer",
    "No buffer space available",
    "Socket is already connected",
    "Socket is not connected",
    "Can't send after socket shutdown",
    "Too many references: can't splice",
    "Operation timed out",
    "Connection refused",
    "Too many levels of symbolic links",
    "File name too long",
    "Host is down",
    "No route to host",
    "Directory not empty",
    "Too many processes",
    "Too many users",
    "Disc quota exceeded",
    "Stale NFS file handle",
    "Too many levels of remote in path",
    "RPC struct is bad",
    "RPC version wrong",
    "RPC prog. not avail",
    "Program version wrong",
    "Bad procedure for program",
    "No locks available",
    "Function not implemented",
    "Inappropriate file type or format",
    "Authentication error",
    "Need authenticator",
    "Device power is off",
    "Device error",
    "Value too large to be stored in data type",
    "Bad executable (or shared library)",
    "Bad CPU type in executable",
    "Shared library version mismatch",
    "Malformed Mach-o file",
    "Operation canceled",
    "Identifier removed",
    "No message of desired type",
    "Illegal byte sequence",
    "Attribute not found",
    "Bad message",
    "EMULTIHOP (Reserved)",
    "No message available on STREAM",
    "ENOLINK (Reserved)",
    "No STREAM resources",
    "Not a STREAM",
    "Protocol error",
    "STREAM ioctl timeout",
    "Operation not supported on socket",
    "Policy not found",
    "State not recoverable",
    "Previous owner died",
    "Interface output queue is full",
    "Capabilities insufficient",
};

static const char* const sigs[] = {
    "Signal 0", "Hangup", "Interrupt", "Quit", "Illegal instruction", "Trace/BPT trap", "Abort trap", "EMT trap",
    "Floating point exception", "Killed", "Bus error", "Segmentation fault", "Bad system call", "Broken pipe",
    "Alarm clock", "Terminated", "Urgent I/O condition", "Suspended (signal)", "Suspended", "Continued",
    "Child exited", "Stopped (tty input)", "Stopped (tty output)", "I/O possible", "Cputime limit exceeded",
    "Filesize limit exceeded", "Virtual timer expired", "Profiling timer expired", "Window size changes",
    "Information request", "User defined signal 1", "User defined signal 2"};

static const char* const signames[] = {"Signal 0", "hup",  "int",   "quit", "ill",  "trap", "abrt", "emt",
                                       "fpe",      "kill", "bus",   "segv", "sys",  "pipe", "alrm", "term",
                                       "urg",      "stop", "tstp",  "cont", "chld", "ttin", "ttou", "io",
                                       "xcpu",     "xfsz", "vtalrm", "prof", "winch", "info", "usr1", "usr2"};

#define N(a) ((int)(sizeof(a) / sizeof(*(a))))

// What perror writes to stderr, read back from a file.
static int perror_text(const char* prefix, int e, char* out, size_t size) {
  char path[96];
  int fd, saved = dup(2), n;

  snprintf(path, sizeof path, "/tmp/macho-emu-errno-%d", (int)getpid());
  fd = open(path, O_RDWR | O_CREAT | O_TRUNC, 0600);
  if (fd < 0 || saved < 0)
    return -1;
  dup2(fd, 2);
  errno = e;
  perror(prefix);
  dup2(saved, 2);
  close(saved);
  lseek(fd, 0, SEEK_SET);
  n = (int)read(fd, out, size - 1);
  close(fd);
  unlink(path);
  out[n < 0 ? 0 : n] = 0;
  return n;
}

int main(void) {
  char b[100];
  int i;

  CHECK(N(errs) == 108 && sys_nerr == 108);
  for (i = 0; i < N(errs); i++) {
    errno = 0;
    SAME(strerror(i), errs[i]);
    CHECK(errno == 0);
    SAME(sys_errlist[i], errs[i]);
  }

  // Values outside the table: the text, and EINVAL in errno.
  errno = 0;
  SAME(strerror(108), "Unknown error: 108");
  CHECK(errno == EINVAL);
  SAME(strerror(-1), "Unknown error: -1");
  SAME(strerror(1000), "Unknown error: 1000");
  SAME(strerror(-2147483647 - 1), "Unknown error: -2147483648");

  // strerror_r returns the error and leaves errno alone; the text is cut to the buffer.
  errno = 99;
  CHECK(strerror_r(2, b, sizeof b) == 0);
  SAME(b, "No such file or directory");
  CHECK(strerror_r(2, b, 5) == ERANGE);
  SAME(b, "No s");
  memset(b, 'x', sizeof b);
  CHECK(strerror_r(2, b, 0) == ERANGE && b[0] == 'x');
  CHECK(strerror_r(1000, b, sizeof b) == EINVAL);
  SAME(b, "Unknown error: 1000");
  CHECK(strerror_r(-5, b, sizeof b) == EINVAL);
  SAME(b, "Unknown error: -5");
  CHECK(strerror_r(0, b, sizeof b) == 0);
  SAME(b, "Undefined error: 0");
  CHECK(strerror_r(1000, b, 8) == EINVAL);
  SAME(b, "Unknown");
  CHECK(errno == 99);

  CHECK(NSIG == 32 && N(sigs) == 32);
  for (i = 0; i < NSIG; i++) {
    SAME(sys_siglist[i], sigs[i]);
    SAME(sys_signame[i], signames[i]);
    snprintf(b, sizeof b, i ? "%s: %d" : "Unknown signal: %d", sigs[i], i);
    if (!i)
      snprintf(b, sizeof b, "Unknown signal: 0");
    SAME(strsignal(i), b);
  }

  SAME(strsignal(-1), "Unknown signal: -1");
  SAME(strsignal(32), "Unknown signal: 32");
  SAME(strsignal(1000), "Unknown signal: 1000");

  SAME(gai_strerror(0), "Unknown error");
  SAME(gai_strerror(EAI_ADDRFAMILY), "Address family for nodename not supported");
  SAME(gai_strerror(EAI_AGAIN), "Temporary failure in name resolution");
  SAME(gai_strerror(EAI_BADFLAGS), "Invalid value for ai_flags");
  SAME(gai_strerror(EAI_FAIL), "Non-recoverable failure in name resolution");
  SAME(gai_strerror(EAI_FAMILY), "ai_family not supported");
  SAME(gai_strerror(EAI_MEMORY), "Memory allocation failure");
  SAME(gai_strerror(EAI_NODATA), "No address associated with nodename");
  SAME(gai_strerror(EAI_NONAME), "nodename nor servname provided, or not known");
  SAME(gai_strerror(EAI_SERVICE), "servname not supported for ai_socktype");
  SAME(gai_strerror(EAI_SOCKTYPE), "ai_socktype not supported");
  SAME(gai_strerror(EAI_SYSTEM), "System error");
  SAME(gai_strerror(EAI_BADHINTS), "Bad hints");
  SAME(gai_strerror(EAI_PROTOCOL), "ai_protocol not supported");
  SAME(gai_strerror(EAI_OVERFLOW), "argument buffer overflow");
  SAME(gai_strerror(15), "Unknown error");
  SAME(gai_strerror(-1), "Unknown error");

  // perror: "<prefix>: <text>\n", or the text alone for a null or empty prefix.
  CHECK(perror_text("pre", ENOENT, b, sizeof b) > 0);
  SAME(b, "pre: No such file or directory\n");
  perror_text("", EACCES, b, sizeof b);
  SAME(b, "Permission denied\n");
  perror_text(NULL, 0, b, sizeof b);
  SAME(b, "Undefined error: 0\n");
  perror_text("x", 1000, b, sizeof b);
  SAME(b, "x: Unknown error: 1000\n");
  return 0;
}
