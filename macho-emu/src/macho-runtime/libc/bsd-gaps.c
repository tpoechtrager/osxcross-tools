/* Functions that shells and similar programs import from libSystem. The user and group database, the service
   database and the terminal process group have nothing behind them in the emulator; the regular expression and
   fnmatch functions are not implemented and fail. */
#include <errno.h>
#include <fnmatch.h>
#include <grp.h>
#include <netdb.h>
#include <pwd.h>
#include <regex.h>
#include <signal.h>
#include <sys/resource.h>
#include <sys/select.h>
#include <sys/types.h>
#include <sys/ioctl.h>
#include <termios.h>
#include <time.h>
#include <util.h>
#include <unistd.h>

int setuid(uid_t uid) {
  if (uid == getuid() || uid == geteuid())
    return 0;
  errno = EPERM;
  return -1;
}

int setgid(gid_t gid) {
  if (gid == getgid() || gid == getegid())
    return 0;
  errno = EPERM;
  return -1;
}

void setpwent(void) {}
void endpwent(void) {}
struct passwd* getpwent(void) { return NULL; }
void setgrent(void) {}
void endgrent(void) {}
struct group* getgrent(void) { return NULL; }
void setservent(int stayopen) { (void)stayopen; }
void endservent(void) {}
struct servent* getservent(void) { return NULL; }

char* ttyname(int fd) {
  errno = isatty(fd) ? ENOENT : ENOTTY;
  return NULL;
}

int getdtablesize(void) {
  struct rlimit rl;

  if (getrlimit(RLIMIT_NOFILE, &rl))
    return 256;
  return rl.rlim_cur > 0x7fffffff ? 0x7fffffff : (int)rl.rlim_cur;
}

pid_t tcgetpgrp(int fd) {
  if (!isatty(fd)) {
    errno = ENOTTY;
    return -1;
  }
  return getpgrp();
}

int tcsetpgrp(int fd, pid_t pgrp) {
  (void)pgrp;
  if (!isatty(fd)) {
    errno = ENOTTY;
    return -1;
  }
  return 0;
}

int pselect(int n, fd_set* r, fd_set* w, fd_set* e, const struct timespec* ts, const sigset_t* mask) {
  struct timeval tv, *tvp = NULL;
  sigset_t old;
  int rc, saved;

  if (ts) {
    tv.tv_sec = ts->tv_sec;
    tv.tv_usec = ts->tv_nsec / 1000;
    tvp = &tv;
  }
  if (mask)
    sigprocmask(SIG_SETMASK, mask, &old);
  rc = select(n, r, w, e, tvp);
  saved = errno;
  if (mask)
    sigprocmask(SIG_SETMASK, &old, NULL);
  errno = saved;
  return rc;
}

int regcomp(regex_t* preg, const char* pattern, int cflags) {
  (void)preg;
  (void)pattern;
  (void)cflags;
  return REG_ESPACE;
}

int regexec(const regex_t* preg, const char* s, size_t n, regmatch_t m[], int eflags) {
  (void)preg;
  (void)s;
  (void)n;
  (void)m;
  (void)eflags;
  return REG_NOMATCH;
}

size_t regerror(int code, const regex_t* preg, char* buf, size_t size) {
  static const char msg[] = "regular expressions are not implemented";

  (void)code;
  (void)preg;
  if (size) {
    size_t i;

    for (i = 0; i + 1 < size && msg[i]; i++)
      buf[i] = msg[i];
    buf[i] = 0;
  }
  return sizeof msg;
}

void regfree(regex_t* preg) {
  (void)preg;
}

int fnmatch(const char* pattern, const char* string, int flags) {
  (void)pattern;
  (void)string;
  (void)flags;
  return FNM_NOMATCH;
}

/* There are no pseudo terminals. */
int openpty(int* amaster, int* aslave, char* name, struct termios* termp, struct winsize* winp) {
  (void)amaster; (void)aslave; (void)name; (void)termp; (void)winp;
  errno = ENOSYS;
  return -1;
}

pid_t forkpty(int* amaster, char* name, struct termios* termp, struct winsize* winp) {
  (void)amaster; (void)name; (void)termp; (void)winp;
  errno = ENOSYS;
  return -1;
}

int login_tty(int fd) {
  (void)fd;
  errno = ENOSYS;
  return -1;
}
