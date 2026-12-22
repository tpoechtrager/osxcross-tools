// Calls that shells import: setuid and setgid to the own ids, getdtablesize, ttyname and tcgetpgrp on a file,
// pselect with a timeout and a signal mask, and the end calls of the user, group and service databases. Exit code:
// the number of the first failed check.
#include <errno.h>
#include <fcntl.h>
#include <grp.h>
#include <netdb.h>
#include <pwd.h>
#include <signal.h>
#include <sys/select.h>
#include <time.h>
#include <unistd.h>

#define CHECK(n, c) do { if (!(c)) return n; } while (0)

int main(void) {
  CHECK(1, setuid(getuid()) == 0 && setgid(getgid()) == 0);
  CHECK(2, getdtablesize() >= 20);
  int fd = open("/dev/null", O_RDONLY);
  errno = 0;
  CHECK(3, ttyname(fd) == NULL && errno == ENOTTY);
  errno = 0;
  CHECK(4, tcgetpgrp(fd) == -1 && errno == ENOTTY);
  setpwent(); endpwent(); setgrent(); endgrent(); setservent(0); endservent();

  fd_set r;
  FD_ZERO(&r);
  FD_SET(fd, &r);
  struct timespec ts = {0, 1000000};
  sigset_t m;
  sigemptyset(&m);
  CHECK(5, pselect(fd + 1, &r, NULL, NULL, &ts, &m) == 1);
  int p[2];
  CHECK(6, pipe(p) == 0);
  FD_ZERO(&r);
  FD_SET(p[0], &r);
  CHECK(7, pselect(p[0] + 1, &r, NULL, NULL, &ts, &m) == 0);
  return 0;
}
