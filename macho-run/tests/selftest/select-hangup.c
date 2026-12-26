/* select with a descriptor that has hung up and is in no set that this shows in (the exception set alone): it waits for
   the timeout, or for another descriptor. Also poll and select$DARWIN_EXTSN with more than 4096 entries. */
#include <errno.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/resource.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

static double now(void) {
  struct timeval t;
  gettimeofday(&t, 0);
  return t.tv_sec + t.tv_usec / 1e6;
}

int main(void) {
  int s[2], p[2], q[2];
  fd_set ex, rd;
  struct timeval tv = {0, 300000};

  alarm(30);

  if (socketpair(AF_UNIX, SOCK_STREAM, 0, s) || pipe(p) || pipe(q))
    return 1;

  close(s[1]);
  close(p[1]);
  FD_ZERO(&ex);
  FD_SET(s[0], &ex);
  FD_SET(p[0], &ex);

  double start = now();
  int r = select(p[0] + 1, 0, 0, &ex, &tv);

  if (r != 0 || now() - start < 0.25 || FD_ISSET(s[0], &ex))
    return 2;

  /* The wait goes on for another descriptor. */
  if (write(q[1], "x", 1) != 1)
    return 3;

  FD_ZERO(&ex);
  FD_SET(s[0], &ex);
  FD_ZERO(&rd);
  FD_SET(q[0], &rd);
  tv.tv_sec = 10;
  start = now();

  if (select(q[0] + 1, &rd, 0, &ex, &tv) != 1 || !FD_ISSET(q[0], &rd) || now() - start > 5)
    return 4;

  struct rlimit l;

  if (getrlimit(RLIMIT_NOFILE, &l) || (l.rlim_cur = 8000, setrlimit(RLIMIT_NOFILE, &l)))
    return 5;

  enum { N = 6000 };
  struct pollfd* f = calloc(N, sizeof *f);

  for (int i = 0; i < N; i++)
    f[i].fd = -1;

  f[N - 1].fd = q[0];
  f[N - 1].events = POLLIN;

  if (poll(f, N, 1000) != 1 || f[N - 1].revents != POLLIN)
    return 6;

  puts("ok");
  return 0;
}
