
// Selected LLVM Support services. Process calls live in process.c.
#include <sys/resource.h>
#include <sys/utsname.h>
#include <sys/time.h>
#include <unistd.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <time.h>
#include <fcntl.h>

void _Exit(int status) {
  _exit(status);
}

char* strdup(const char* s) {
  size_t n = strlen(s) + 1;
  char* p = malloc(n);
  return p ? memcpy(p, s, n) : NULL;
}

/* Mac Catalyst programs import it; LLVM's timer then reports 0. */
int proc_pid_rusage(int pid, int flavor, void* buffer) {
  (void)pid;
  (void)flavor;
  (void)buffer;
  errno = ENOSYS;
  return -1;
}

int backtrace(void** p, int n) {
  (void)p;
  (void)n;
  return 0;
}

int task_get_exception_ports(void) {
  return 5;
}

int task_set_exception_ports(void) {
  return 5;
}

#include <stdarg.h>
#include <stdint.h>
#include <sys/mman.h>
#include <sys/syslimits.h>
extern int emu_info(uintptr_t, void*, unsigned);

int _NSGetExecutablePath(char* buf, uint32_t* size) {
  char path[PATH_MAX];

  if (emu_info(0, path, 7))
    return -1;
  size_t need = strlen(path) + 1;

  if (*size < need || !buf) {
    *size = need;
    return -1;
  }

  memcpy(buf, path, need);
  return 0;
}

int posix_madvise(void* p, size_t n, int advice) {
  (void)p;
  (void)n;
  (void)advice;
  return 0;
}

/* ---- calls that AddressSanitizer wraps (the results as measured on macOS 26) ---- */
#include <signal.h>
#include <stdio.h>
#include <sys/timeb.h>
#include <sys/times.h>
#include <sys/wait.h>

extern pid_t fork(void);
extern char* mktemp(char*);

/* The host provides the entropy of arc4random; there is nothing to add to. */
void arc4random_addrandom(unsigned char* data, int len) {
  (void)data;
  (void)len;
}

char* ctermid_r(char* s) {
  if (!s)
    return NULL;
  strcpy(s, "/dev/tty");
  return s;
}

/* The system call of fork without the atfork handlers: this C library has none. */
pid_t __fork(void) {
  return fork();
}

int ftime(struct timeb* tb) {
  struct timeval tv;
  struct timezone tz = {0, 0};

  if (gettimeofday(&tv, &tz) < 0)
    return -1;
  tb->time = tv.tv_sec;
  tb->millitm = (unsigned short)(tv.tv_usec / 1000);
  tb->timezone = (short)tz.tz_minuteswest;
  tb->dstflag = (short)tz.tz_dsttime;
  return 0;
}

/* In ticks of CLK_TCK (100 per second); the result counts from an arbitrary point (the monotonic clock). */
clock_t times(struct tms* t) {
  struct rusage self, children;
  struct timespec now;

  if (getrusage(RUSAGE_SELF, &self) || getrusage(RUSAGE_CHILDREN, &children) || clock_gettime(CLOCK_MONOTONIC, &now))
    return (clock_t)-1;
#define TICKS(tv) ((clock_t)(tv).tv_sec * 100 + (clock_t)(tv).tv_usec / 10000)
  t->tms_utime = TICKS(self.ru_utime);
  t->tms_stime = TICKS(self.ru_stime);
  t->tms_cutime = TICKS(children.ru_utime);
  t->tms_cstime = TICKS(children.ru_stime);
#undef TICKS
  return (clock_t)now.tv_sec * 100 + (clock_t)(now.tv_nsec / 10000000);
}

/* Reads up to 128 characters (_PASSWORD_LEN) from /dev/tty, else from stdin. The terminal keeps echoing:
   tcsetattr is not supported. */
char* getpass(const char* prompt) {
  static char buf[129];
  int fd = open("/dev/tty", O_RDWR | O_CLOEXEC), in = fd < 0 ? 0 : fd, out = fd < 0 ? 2 : fd;
  size_t n = 0;
  char c;

  write(out, prompt, strlen(prompt));
  while (read(in, &c, 1) == 1 && c != '\n' && c != '\r')
    if (n < sizeof buf - 1)
      buf[n++] = c;
  buf[n] = 0;
  write(out, "\n", 1);
  if (fd >= 0)
    close(fd);
  return buf;
}

int mlockall(int flags) {
  (void)flags;
  errno = ENOSYS;
  return -1;
}

int munlockall(void) {
  errno = ENOSYS;
  return -1;
}

/* The first writable directory of TMPDIR, dir, /var/tmp and /tmp; prefix "tmp." by default, then 6 random
   characters. */
char* tempnam(const char* dir, const char* prefix) {
  const char* dirs[4] = {getenv("TMPDIR"), dir, "/var/tmp/", "/tmp/"};

  if (!prefix)
    prefix = "tmp.";
  for (int i = 0; i < 4; i++) {
    const char* d = dirs[i];
    size_t n;
    char* name;

    if (!d || !*d || access(d, W_OK))
      continue;
    n = strlen(d);
    if (!(name = malloc(n + 1 + strlen(prefix) + 7)))
      return NULL;
    strcpy(name, d);
    if (d[n - 1] != '/')
      strcat(name, "/");
    strcat(name, prefix);
    strcat(name, "XXXXXX");
    if (*mktemp(name))
      return name;
    free(name);
  }
  return NULL;
}

/* The host's name of the terminal (/proc/self/fd of a Linux host: the descriptors of the program are those of the
   loader), else /dev/tty. */
int ttyname_r(int fd, char* buf, size_t len) {
  char link[32], path[1024];
  ssize_t n;

  if (fcntl(fd, F_GETFD) < 0)
    return EBADF;
  if (!isatty(fd))
    return ENOTTY;
  snprintf(link, sizeof link, "/proc/self/fd/%d", fd);
  n = readlink(link, path, sizeof path - 1);
  if (n <= 0 || path[0] != '/')
    n = (ssize_t)strlen(strcpy(path, "/dev/tty"));
  path[n] = 0;
  if ((size_t)n + 1 > len)
    return ERANGE;
  memcpy(buf, path, (size_t)n + 1);
  return 0;
}

char* ttyname(int fd) {
  static char buf[1024];
  int e = ttyname_r(fd, buf, sizeof buf);

  if (e) {
    errno = e;
    return NULL;
  }
  return buf;
}

/* Catches the signals of the set with a handler of its own while they are unblocked in sigsuspend, then puts the
   old handlers back. A signal that is already pending arrives at once. */
static volatile int sigwait_got;

static void sigwait_catch(int sig) {
  sigwait_got = sig;
}

int sigwait(const sigset_t* set, int* sig) {
  struct sigaction sa, old[NSIG];
  sigset_t mask;
  int s;

  memset(&sa, 0, sizeof sa);
  sa.sa_handler = sigwait_catch;
  sigfillset(&sa.sa_mask);
  sigprocmask(SIG_BLOCK, NULL, &mask);
  sigwait_got = 0;
  for (s = 1; s < NSIG; s++)
    if (sigismember(set, s) && s != SIGKILL && s != SIGSTOP) {
      sigaction(s, &sa, &old[s]);
      sigdelset(&mask, s);
    }
  while (!sigwait_got)
    sigsuspend(&mask);
  for (s = 1; s < NSIG; s++)
    if (sigismember(set, s) && s != SIGKILL && s != SIGSTOP)
      sigaction(s, &old[s], NULL);
  *sig = sigwait_got;
  return 0;
}

/* Through waitpid: WNOWAIT (look without reaping) is not possible and gives EINVAL, and a child that has exited is
   reaped even without WEXITED. */
int waitid(idtype_t type, id_t id, siginfo_t* info, int options) {
  int st, flags = 0;
  pid_t pid, r;

  if (!(options & (WEXITED | WSTOPPED | WCONTINUED)) || (options & WNOWAIT)) {
    errno = EINVAL;
    return -1;
  }
  switch (type) {
  case P_ALL:
    pid = -1;
    break;
  case P_PID:
    pid = (pid_t)id;
    break;
  case P_PGID:
    pid = -(pid_t)id;
    break;
  default:
    errno = EINVAL;
    return -1;
  }
  if (options & WNOHANG)
    flags |= WNOHANG;
  if (options & WSTOPPED)
    flags |= WUNTRACED;
  if (options & WCONTINUED)
    flags |= WCONTINUED;
  if ((r = waitpid(pid, &st, flags)) < 0)
    return -1;
  memset(info, 0, sizeof *info);
  if (!r)
    return 0;
  info->si_signo = SIGCHLD;
  info->si_pid = r;
  if (WIFEXITED(st)) {
    info->si_code = CLD_EXITED;
    info->si_status = WEXITSTATUS(st);
  } else if (WIFSIGNALED(st)) {
    info->si_code = WCOREDUMP(st) ? CLD_DUMPED : CLD_KILLED;
    info->si_status = WTERMSIG(st);
  } else if (WIFSTOPPED(st)) {
    info->si_code = CLD_STOPPED;
    info->si_status = WSTOPSIG(st);
  } else {
    info->si_code = CLD_CONTINUED;
    info->si_status = SIGCONT;
  }
  return 0;
}

/* The headers of every SDK name realpath realpath$DARWIN_EXTSN; the plain name is the POSIX variant, which behaves
   the same on macOS 26 (a NULL buffer is allocated). */
char* realpath_extsn(const char*, char*) __asm("_realpath$DARWIN_EXTSN");
char* realpath_plain(const char*, char*) __asm("_realpath");

char* realpath_plain(const char* path, char* resolved) {
  return realpath_extsn(path, resolved);
}
