// EV_CLEAR on a TCP connection whose peer has closed: one event for the end, and one more for each later change of the
// connection (an error, the other direction). The expected lines are those of macOS 27.3.
#include <arpa/inet.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/event.h>
#include <sys/socket.h>
#include <unistd.h>

#define CHECK(c)                                                                                                       \
  do {                                                                                                                 \
    if (!(c)) {                                                                                                        \
      printf("kqueue-eof-once: line %d: %s\n", __LINE__, #c);                                                          \
      return 1;                                                                                                        \
    }                                                                                                                  \
  } while (0)

static int r, w, kq;

static int connection(void) {
  struct sockaddr_in a;
  socklen_t l = sizeof a;
  int on = 1;
  memset(&a, 0, sizeof a);
  a.sin_family = AF_INET;
  a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  int s = socket(AF_INET, SOCK_STREAM, 0);
  if (s < 0 || bind(s, (void *)&a, l) || listen(s, 1) || getsockname(s, (void *)&a, &l))
    return 0;
  w = socket(AF_INET, SOCK_STREAM, 0);
  if (w < 0 || connect(w, (void *)&a, l) || setsockopt(w, IPPROTO_TCP, TCP_NODELAY, &on, sizeof on))
    return 0;
  r = accept(s, 0, 0);
  close(s);
  kq = kqueue();
  return r >= 0 && kq >= 0;
}

static int change(int flags) {
  struct kevent c;
  EV_SET(&c, r, EVFILT_READ, flags, 0, 0, 0);
  return kevent(kq, &c, 1, 0, 0, 0) == 0;
}

// The data of the next event, -2 without one within 'ms', -3 for an event without EV_EOF, -4 when kevent fails.
static int next(int ms) {
  struct kevent e;
  struct timespec t = {ms / 1000, ms % 1000 * 1000000};
  int n = kevent(kq, 0, 0, &e, 1, &t);
  if (n != 1)
    return n ? -4 : -2;
  return e.flags & EV_EOF ? (int)e.data : -3;
}

static void closeAll(void) {
  close(r);
  close(w);
  close(kq);
}

int main(void) {
  char buf[16];
  alarm(100);
  signal(SIGPIPE, SIG_IGN);

  // The peer closes its direction, then the rest.
  CHECK(connection() && change(EV_ADD | EV_CLEAR));
  CHECK(shutdown(w, SHUT_WR) == 0 && next(5000) == 0);
  close(w);
  CHECK(next(200) == -2);
  // The reset that answers a write is new.
  CHECK(write(r, "x", 1) == 1 && next(5000) == 0);
  closeAll();

  // So is the end of the own direction.
  CHECK(connection() && change(EV_ADD | EV_CLEAR));
  CHECK(shutdown(w, SHUT_WR) == 0 && next(5000) == 0);
  CHECK(shutdown(r, SHUT_WR) == 0 && next(5000) == 0);
  // EV_ADD and EV_ENABLE report the end again.
  CHECK(change(EV_ADD | EV_CLEAR) && next(5000) == 0);
  CHECK(change(EV_ENABLE) && next(5000) == 0);
  CHECK(next(200) == -2);
  closeAll();

  // The host can report the end of a connection twice.
  int twice = 0;
  for (int i = 0; i < 2000; i++) {
    CHECK(connection() && change(EV_ADD | EV_CLEAR));
    struct kevent e;
    struct timespec t = {5, 0};
    CHECK(write(w, "0123456789", 10) == 10 && kevent(kq, 0, 0, &e, 1, &t) == 1);
    CHECK(read(r, buf, 10) == 10);
    close(w);
    CHECK(next(5000) == 0);
    int second = next(2);
    CHECK(second != -4);
    twice += second != -2;
    closeAll();
  }
  if (twice) {
    printf("kqueue-eof-once: %d of 2000 ends reported twice\n", twice);
    return 1;
  }
  printf("kqueue-eof-once: ok\n");
  return 0;
}
