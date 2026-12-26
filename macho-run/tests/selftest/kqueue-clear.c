/* EV_CLEAR of kqueue: every arrival gives an event, also when the program has read in between and the same amount or
   less arrives: sockets, pipes, listening sockets, files and EOF, with the flags that hold an event back (EV_DISABLE,
   EV_DISPATCH, NOTE_LOWAT), duplicated and reused descriptors, fork, two kqueues and several waiting threads. A wait
   while old data stays unread must not use the CPU. The output is compared with that of macOS 27.3. */
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/event.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>
#include <TargetConditionals.h>
#if TARGET_OS_WATCH /* the watchOS SDK marks fork unavailable; the C library of the emulator has it */
extern pid_t watch_fork(void) __asm__("_fork");
#define fork watch_fork
#endif

static char buf[1 << 16];

static void die(const char* what) {
  printf("%s: %s\n", what, strerror(errno));
  exit(1);
}

static void change(int kq, int fd, int filter, int flags, unsigned fflags, intptr_t data) {
  struct kevent e;

  EV_SET(&e, fd, filter, flags, fflags, data, 0);

  if (kevent(kq, &e, 1, 0, 0, 0) != 0)
    die("change");
}

static int next(int kq, struct kevent* e, int ms) {
  struct timespec ts = {ms / 1000, ms % 1000 * 1000000};

  return kevent(kq, 0, 0, e, 1, &ts);
}

/* An event has to come. */
static void want(int kq, const char* what) {
  struct kevent e;
  int n = next(kq, &e, 10000);

  if (n != 1)
    printf("  %s: LOST\n", what);
  else if (e.filter == EVFILT_WRITE)
    printf("  %s: write%s\n", what, e.flags & EV_EOF ? " EOF" : "");
  else
    printf("  %s: read %ld%s\n", what, (long)e.data, e.flags & EV_EOF ? " EOF" : "");
}

static void none(int kq, const char* what) {
  struct kevent e;
  int n = next(kq, &e, 40);

  if (n == 0)
    printf("  %s: none\n", what);
  else
    printf("  %s: filter %d data %ld flags 0x%x\n", what, e.filter, (long)e.data, e.flags);
}

static void put(int fd, int n) {
  if (write(fd, buf, n) != n)
    die("write");
}

static void get(int fd, int n) {
  if (read(fd, buf, n) != n)
    die("read");
}

static int listener(struct sockaddr_in* a) {
  socklen_t len = sizeof *a;
  int s = socket(AF_INET, SOCK_STREAM, 0);

  memset(a, 0, sizeof *a);
  a->sin_family = AF_INET;
  a->sin_addr.s_addr = htonl(INADDR_LOOPBACK);

  if (s < 0 || bind(s, (struct sockaddr*)a, sizeof *a) || listen(s, 16) || getsockname(s, (struct sockaddr*)a, &len))
    die("listener");
  return s;
}

static int dial(const struct sockaddr_in* a) {
  int s = socket(AF_INET, SOCK_STREAM, 0), on = 1;

  if (s < 0 || connect(s, (const struct sockaddr*)a, sizeof *a))
    die("connect");
  setsockopt(s, IPPROTO_TCP, TCP_NODELAY, &on, sizeof on);
  return s;
}

enum { UNIX, TCP, PIPE };
static const char* const names[] = {"unix", "tcp", "pipe"};

/* p[0] is read, p[1] is written. */
static void channel(int kind, int* p) {
  if (kind == PIPE) {
    if (pipe(p))
      die("pipe");
  } else if (kind == UNIX) {
    if (socketpair(AF_UNIX, SOCK_STREAM, 0, p))
      die("socketpair");
  } else {
    struct sockaddr_in a;
    int l = listener(&a);

    p[1] = dial(&a);
    p[0] = accept(l, 0, 0);
    if (p[0] < 0)
      die("accept");
    close(l);
  }
}

static void reading(int kind) {
  int p[2], kq = kqueue();

  printf("%s, reading\n", names[kind]);
  channel(kind, p);
  change(kq, p[0], EVFILT_READ, EV_ADD | EV_CLEAR, 0, 0);
  none(kq, "empty");
  put(p[1], 100);
  want(kq, "100 bytes");
  none(kq, "the same 100 bytes");
  get(p[0], 100);
  put(p[1], 50);
  want(kq, "50 after 100 were read");
  get(p[0], 50);
  put(p[1], 50);
  want(kq, "the same amount again");
  put(p[1], 7);
  want(kq, "7 more");
  get(p[0], 57);
  none(kq, "all read");
  put(p[1], 9);
  want(kq, "9 bytes");
  shutdown(p[1], SHUT_WR);
  close(p[1]);
  want(kq, "closed with 9 unread");
  get(p[0], 9);
  close(p[0]);
  close(kq);
}

static void eof(int kind) {
  int p[2], kq = kqueue();

  printf("%s, EOF\n", names[kind]);
  channel(kind, p);
  change(kq, p[0], EVFILT_READ, EV_ADD | EV_CLEAR, 0, 0);
  put(p[1], 10);
  want(kq, "10 bytes");
  get(p[0], 10);
  close(p[1]);
  want(kq, "closed after the read");
  none(kq, "the same EOF");
  close(p[0]);
  close(kq);
}

/* Events that come while the knote cannot report, and changes of a knote whose data is still there. */
static void held(int kind) {
  int p[2], kq = kqueue();

  printf("%s, held back\n", names[kind]);
  channel(kind, p);
  change(kq, p[0], EVFILT_READ, EV_ADD | EV_CLEAR, 0, 0);
  put(p[1], 20);
  want(kq, "20 bytes");
  get(p[0], 20);
  change(kq, p[0], EVFILT_READ, EV_DISABLE, 0, 0);
  put(p[1], 20);
  none(kq, "disabled");
  change(kq, p[0], EVFILT_READ, EV_ENABLE, 0, 0);
  want(kq, "enabled");
  change(kq, p[0], EVFILT_READ, EV_DISABLE, 0, 0);
  change(kq, p[0], EVFILT_READ, EV_ENABLE, 0, 0);
  want(kq, "enabled with old data");
  change(kq, p[0], EVFILT_READ, EV_ADD | EV_CLEAR, 0, 0);
  want(kq, "added again with old data");
  get(p[0], 20);
  change(kq, p[0], EVFILT_READ, EV_DELETE, 0, 0);

  change(kq, p[0], EVFILT_READ, EV_ADD | EV_CLEAR | EV_DISPATCH, 0, 0);
  put(p[1], 30);
  want(kq, "dispatch");
  get(p[0], 30);
  put(p[1], 30);
  none(kq, "dispatch, before EV_ENABLE");
  change(kq, p[0], EVFILT_READ, EV_ENABLE | EV_DISPATCH, 0, 0);
  want(kq, "dispatch, after EV_ENABLE");
  get(p[0], 30);
  change(kq, p[0], EVFILT_READ, EV_DELETE, 0, 0);

  change(kq, p[0], EVFILT_READ, EV_ADD | EV_CLEAR | EV_ONESHOT, 0, 0);
  put(p[1], 5);
  want(kq, "oneshot");
  get(p[0], 5);
  put(p[1], 5);
  none(kq, "oneshot is gone");
  change(kq, p[0], EVFILT_READ, EV_ADD | EV_CLEAR | EV_ONESHOT, 0, 0);
  want(kq, "oneshot, added with data there");
  get(p[0], 5);
  close(p[0]);
  close(p[1]);
  close(kq);
}

static void lowat(int kind) {
  int p[2], kq = kqueue();

  printf("%s, NOTE_LOWAT 50\n", names[kind]);
  channel(kind, p);
  change(kq, p[0], EVFILT_READ, EV_ADD | EV_CLEAR, NOTE_LOWAT, 50);
  put(p[1], 30);
  none(kq, "30 bytes");
  put(p[1], 30);
  want(kq, "60 bytes");
  get(p[0], 60);
  put(p[1], 55);
  want(kq, "55 bytes");
  get(p[0], 55);
  change(kq, p[0], EVFILT_READ, EV_DELETE, 0, 0);
  change(kq, p[0], EVFILT_READ, EV_ADD, NOTE_LOWAT, 50);
  put(p[1], 49);
  none(kq, "level, 49 bytes");
  put(p[1], 1);
  want(kq, "level, 50 bytes");
  want(kq, "level, 50 bytes again");
  close(p[0]);
  close(p[1]);
  close(kq);
}

static void* drain(void* arg) {
  usleep(100000);
  while (read(*(int*)arg, buf, sizeof buf) > 0) {
  }
  return 0;
}

/* The space in a channel that the reader empties, full or not. */
static void writing(int kind) {
  int p[2], kq = kqueue();
  pthread_t t;

  printf("%s, writing\n", names[kind]);
  channel(kind, p);
  change(kq, p[1], EVFILT_WRITE, EV_ADD | EV_CLEAR, 0, 0);
  want(kq, "empty");

  put(p[1], 100);
  get(p[0], 100);
  want(kq, "100 bytes written and read");
  put(p[1], 100);
  get(p[0], 100);
  want(kq, "again");

  fcntl(p[1], F_SETFL, O_NONBLOCK);
  while (write(p[1], buf, 4096) > 0) {
  }
  while (write(p[1], buf, 1) > 0) {
  }

  struct kevent e;
  while (next(kq, &e, 0) > 0) { /* of the writes above */
  }

  pthread_create(&t, 0, drain, &p[0]);
  want(kq, "full, then drained");
  close(p[1]);
  pthread_join(t, 0);
  close(p[0]);
  close(kq);
}

struct later {
  int in, out, n;
};

/* Reads N bytes from IN and writes N to OUT while the other thread waits. */
static void* act_later(void* arg) {
  struct later* l = arg;

  usleep(100000);
  if (l->in >= 0)
    get(l->in, l->n);
  if (l->out >= 0)
    put(l->out, l->n);
  return 0;
}

/* Space that becomes free in a channel that was never full. */
static void writing_later(int kind) {
  int p[2], kq = kqueue();
  pthread_t t;
  struct kevent e;

  channel(kind, p);
  change(kq, p[1], EVFILT_WRITE, EV_ADD | EV_CLEAR, 0, 0);

  if (kind != PIPE) {
    struct later l = {p[0], p[1], 100};

    put(p[1], 100);
    while (next(kq, &e, 40) > 0) {
    }
    pthread_create(&t, 0, act_later, &l);
    want(kq, "read and written during the wait");
    pthread_join(t, 0);
  }

  if (kind != TCP) {
    struct later l = {p[0], -1, 100};

    put(p[1], 100);
    while (next(kq, &e, 40) > 0) {
    }
    pthread_create(&t, 0, act_later, &l);
    want(kq, "read during the wait");
    pthread_join(t, 0);
  }
  close(p[0]);
  close(p[1]);
  close(kq);
}

/* A duplicate writes, and the reader has taken everything before the next look. */
static void writing_elsewhere(int kind) {
  int p[2], kq = kqueue(), d;

  channel(kind, p);
  d = dup(p[1]);
  change(kq, p[1], EVFILT_WRITE, EV_ADD | EV_CLEAR, 0, 0);
  want(kq, "empty");
  put(d, 100);
  get(p[0], 100);
  want(kq, "written through a duplicate");
  close(p[0]);
  close(p[1]);
  close(d);
  close(kq);
}

static void listening(void) {
  struct sockaddr_in a;
  int l = listener(&a), kq = kqueue();

  printf("listening\n");
  change(kq, l, EVFILT_READ, EV_ADD | EV_CLEAR, 0, 0);
  none(kq, "no connection");

  for (int i = 0; i < 3; i++) {
    int c = dial(&a);

    want(kq, "connection");
    none(kq, "the same connection");
    close(accept(l, 0, 0));
    close(c);
  }
  close(l);
  close(kq);
}

static void file(void) {
  char name[] = "/tmp/kqueue-clear.XXXXXX";
  int w = mkstemp(name), r = open(name, O_RDONLY), kq = kqueue();

  printf("file\n");
  unlink(name);
  change(kq, r, EVFILT_READ, EV_ADD | EV_CLEAR, 0, 0);
  put(w, 100);
  want(kq, "100 bytes");
  get(r, 100);
  put(w, 50);
  want(kq, "50 bytes");
  none(kq, "the same 50 bytes");
  close(w);
  close(r);
  close(kq);
}

static void descriptors(void) {
  int p[2], q[2], kq = kqueue(), other = kqueue(), d;

  printf("descriptors\n");
  channel(UNIX, p);
  d = dup(p[0]);
  change(kq, p[0], EVFILT_READ, EV_ADD | EV_CLEAR, 0, 0);
  change(other, d, EVFILT_READ, EV_ADD | EV_CLEAR, 0, 0);
  put(p[1], 3);
  want(kq, "the descriptor");
  want(other, "its duplicate in another kqueue");
  get(d, 3);
  close(p[0]);
  put(p[1], 3);
  none(kq, "closed");
  want(other, "the duplicate remains");
  get(d, 3);

  channel(UNIX, q); /* q[0] takes the number of p[0] */
  printf("  reused: %d\n", q[0] == p[0]);
  put(p[1], 3);
  none(kq, "reused, not added");
  get(d, 3);
  change(kq, q[0], EVFILT_READ, EV_ADD | EV_CLEAR, 0, 0);
  put(q[1], 4);
  want(kq, "reused");
  get(q[0], 4);

  dup2(d, q[0]);
  put(p[1], 5);
  none(kq, "replaced by dup2");
  change(kq, q[0], EVFILT_READ, EV_ADD | EV_CLEAR, 0, 0);
  want(kq, "dup2, added again");
  close(kq);
  close(other);
  close(d);
  close(p[1]);
  close(q[0]);
  close(q[1]);
}

/* The child reads what the event of the parent was about. */
static void forked(int kind) {
  int p[2], kq = kqueue(), status;
  pid_t pid;

  printf("%s, fork\n", names[kind]);
  channel(kind, p);
  change(kq, p[0], EVFILT_READ, EV_ADD | EV_CLEAR, 0, 0);
  put(p[1], 40);
  want(kq, "40 bytes");
  fflush(stdout);
  pid = fork();

  if (pid == 0) {
    get(p[0], 40);
    put(p[1], 40);
    _exit(0);
  }

  waitpid(pid, &status, 0);
  want(kq, "40 other bytes");
  get(p[0], 40);
  put(p[1], 2);
  want(kq, "2 bytes after the child");
  close(p[0]);
  close(p[1]);
  close(kq);
}

struct waiter {
  int kq, got;
};

static void* wait_one(void* arg) {
  struct waiter* w = arg;
  struct kevent e;

  w->got = next(w->kq, &e, 10000) == 1 ? (int)e.ident : -1;
  return 0;
}

/* Two sockets get data at once, and each of the threads takes one event. */
static void waiting(void) {
  int p[2], q[2], kq = kqueue(), ok = 0;

  channel(UNIX, p);
  channel(UNIX, q);
  change(kq, p[0], EVFILT_READ, EV_ADD | EV_CLEAR, 0, 0);
  change(kq, q[0], EVFILT_READ, EV_ADD | EV_CLEAR, 0, 0);

  for (int i = 0; i < 100; i++) {
    struct waiter w[2] = {{kq, 0}, {kq, 0}};
    pthread_t t[2];

    for (int j = 0; j < 2; j++)
      pthread_create(&t[j], 0, wait_one, &w[j]);
    if (i % 2)
      usleep(1000);
    put(p[1], 6);
    put(q[1], 6);
    for (int j = 0; j < 2; j++)
      pthread_join(t[j], 0);
    ok += (w[0].got == p[0] && w[1].got == q[0]) || (w[0].got == q[0] && w[1].got == p[0]);
    get(p[0], 6);
    get(q[0], 6);
  }

  printf("two threads: %d\n", ok);
  close(p[0]);
  close(p[1]);
  close(q[0]);
  close(q[1]);
  close(kq);
}

enum { ROUNDS = 3000 };

static void* echo(void* arg) {
  int fd = *(int*)arg;
  char b[64];
  ssize_t n;

  while ((n = read(fd, b, sizeof b)) > 0) {
    if (write(fd, b, (size_t)n) != n)
      break;
  }
  return 0;
}

/* As a network poller works: read until EAGAIN, then wait for the next event. */
static void rounds(int kind) {
  int p[2], kq = kqueue(), i, lost = 0;
  pthread_t t;

  channel(kind, p);
  fcntl(p[0], F_SETFL, O_NONBLOCK);
  change(kq, p[0], EVFILT_READ, EV_ADD | EV_CLEAR, 0, 0);
  change(kq, p[0], EVFILT_WRITE, EV_ADD | EV_CLEAR, 0, 0);
  pthread_create(&t, 0, echo, &p[1]);

  for (i = 0; i < ROUNDS && !lost; i++) {
    char b[64];

    put(p[0], 1 + i % 3);

    while (read(p[0], b, sizeof b) < 0) {
      struct kevent e;

      if (next(kq, &e, 10000) != 1) {
        lost = 1;
        break;
      }
    }
  }

  printf("%s, rounds: %d%s\n", names[kind], i, lost ? " LOST" : "");
  close(p[0]);
  pthread_join(t, 0);
  close(p[1]);
  close(kq);
}

static double cpu(void) {
  struct rusage r;

  getrusage(RUSAGE_SELF, &r);
  return r.ru_utime.tv_sec + r.ru_stime.tv_sec + (r.ru_utime.tv_usec + r.ru_stime.tv_usec) / 1e6;
}

/* Data that was reported and stays unread, or that is less than NOTE_LOWAT. */
static void idle(int kind) {
  int p[2], kq = kqueue();
  struct kevent e;

  channel(kind, p);
  change(kq, p[0], EVFILT_READ, EV_ADD | EV_CLEAR, 0, 0);
  change(kq, p[1], EVFILT_WRITE, EV_ADD | EV_CLEAR, 0, 0);
  put(p[1], 10);
  while (next(kq, &e, 50) > 0) {
  }
  double t = cpu();
  int n = next(kq, &e, 500);
  t = cpu() - t;
  printf("%s, idle: %d %s\n", names[kind], n, t < 0.15 ? "ok" : "BUSY");

  change(kq, p[0], EVFILT_READ, EV_DELETE, 0, 0);
  change(kq, p[0], EVFILT_READ, EV_ADD, NOTE_LOWAT, 50);
  t = cpu();
  n = next(kq, &e, 500);
  t = cpu() - t;
  printf("%s, idle below NOTE_LOWAT: %d %s\n", names[kind], n, t < 0.15 ? "ok" : "BUSY");
  close(p[0]);
  close(p[1]);
  close(kq);
}

static void idle_child(void) {
  int status;
  pid_t pid;

  fflush(stdout);
  pid = fork();

  if (pid == 0) {
    struct kevent e;
    int kq = kqueue();
    double t = cpu();
    int n = next(kq, &e, 500);

    t = cpu() - t;
    printf("idle after fork: %d %s\n", n, t < 0.15 ? "ok" : "BUSY");
    fflush(stdout);
    _exit(0);
  }

  waitpid(pid, &status, 0);
}

int main(void) {
  signal(SIGPIPE, SIG_IGN);

  for (int kind = UNIX; kind <= PIPE; kind++) {
    reading(kind);
    eof(kind);
    held(kind);
    lowat(kind);
    writing(kind);
    writing_later(kind);
    writing_elsewhere(kind);
    forked(kind);
    if (kind != PIPE)
      rounds(kind);
    idle(kind);
  }

  listening();
  file();
  descriptors();
  waiting();
  idle_child();
  return 0;
}
