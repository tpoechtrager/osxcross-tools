/* The texts of errno values and signal numbers, as in Darwin's libc (macOS 26). */
#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#define MRUN_NERR 108

const char* const sys_errlist[MRUN_NERR + 1] = {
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
    0};
const int sys_nerr = MRUN_NERR;

/* Darwin keeps the text of an unknown value in a buffer per thread; here it is one buffer. */
char* strerror(int e) {
  static char buf[48];

  if (e >= 0 && e < MRUN_NERR)
    return (char*)sys_errlist[e];
  snprintf(buf, sizeof buf, "Unknown error: %d", e);
  errno = EINVAL;
  return buf;
}

/* Returns EINVAL for an unknown value and ERANGE when the text does not fit; the text is cut to the buffer in both
   cases. Does not touch errno. */
int strerror_r(int e, char* b, size_t n) {
  char tmp[48];
  const char* s;
  int r = 0;
  size_t len;

  if (e >= 0 && e < MRUN_NERR) {
    s = sys_errlist[e];
  } else {
    snprintf(tmp, sizeof tmp, "Unknown error: %d", e);
    s = tmp;
    r = EINVAL;
  }

  len = strlen(s);
  if (n) {
    size_t k = len < n ? len : n - 1;

    memcpy(b, s, k);
    b[k] = 0;
  }

  if (len >= n && !r)
    r = ERANGE;
  return r;
}

/* perror writes with one system call and no stdio, so that it does not touch the buffers of stderr. */
void perror(const char* s) {
  const char* m = strerror(errno);

  if (s && *s) {
    write(2, s, strlen(s));
    write(2, ": ", 2);
  }

  write(2, m, strlen(m));
  write(2, "\n", 1);
}

const char* const sys_siglist[NSIG] = {
    "Signal 0",
    "Hangup",
    "Interrupt",
    "Quit",
    "Illegal instruction",
    "Trace/BPT trap",
    "Abort trap",
    "EMT trap",
    "Floating point exception",
    "Killed",
    "Bus error",
    "Segmentation fault",
    "Bad system call",
    "Broken pipe",
    "Alarm clock",
    "Terminated",
    "Urgent I/O condition",
    "Suspended (signal)",
    "Suspended",
    "Continued",
    "Child exited",
    "Stopped (tty input)",
    "Stopped (tty output)",
    "I/O possible",
    "Cputime limit exceeded",
    "Filesize limit exceeded",
    "Virtual timer expired",
    "Profiling timer expired",
    "Window size changes",
    "Information request",
    "User defined signal 1",
    "User defined signal 2"};

const char* const sys_signame[NSIG] = {"Signal 0", "hup",  "int",  "quit", "ill",    "trap", "abrt", "emt",
                                       "fpe",      "kill", "bus",  "segv", "sys",    "pipe", "alrm", "term",
                                       "urg",      "stop", "tstp", "cont", "chld",   "ttin", "ttou", "io",
                                       "xcpu",     "xfsz", "vtalrm", "prof", "winch", "info", "usr1", "usr2"};

/* macOS 26 appends ": <number>" to the text of a known signal. */
char* strsignal(int n) {
  static char buf[64];

  if (n > 0 && n < NSIG)
    snprintf(buf, sizeof buf, "%s: %d", sys_siglist[n], n);
  else
    snprintf(buf, sizeof buf, "Unknown signal: %d", n);
  return buf;
}
