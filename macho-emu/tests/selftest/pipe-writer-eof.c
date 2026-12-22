/* An anonymous pipe has no links, and EVFILT_READ on its write end reports EV_EOF when the reader closes. */
#include <stdio.h>
#include <sys/event.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

int main(void) {
  int p[2];
  struct stat st;
  if (pipe(p) || fstat(p[1], &st))
    return 1;
  printf("fifo: %d links: %d\n", S_ISFIFO(st.st_mode), (int)st.st_nlink);
  int kq = kqueue();
  struct kevent ev;
  struct timespec none = {0, 0};
  EV_SET(&ev, p[1], EVFILT_READ, EV_ADD, 0, 0, 0);
  if (kevent(kq, &ev, 1, 0, 0, 0))
    return 1;
  printf("open: %d\n", kevent(kq, 0, 0, &ev, 1, &none));
  close(p[0]);
  int n = kevent(kq, 0, 0, &ev, 1, &none);
  printf("closed: %d %d\n", n, n == 1 && (ev.flags & EV_EOF) != 0);
  return 0;
}
