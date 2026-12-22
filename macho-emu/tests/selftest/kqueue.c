/* kqueue, kevent and kevent64: the filters READ, WRITE (pipes, sockets, files), TIMER, SIGNAL, PROC, VNODE and USER,
   the flags EV_ADD, EV_DELETE, EV_ENABLE, EV_DISABLE, EV_ONESHOT, EV_CLEAR, EV_DISPATCH and EV_RECEIPT, udata, and
   the errors of a change list. A second thread waits in kevent while the main thread makes the event happen. Each
   line is compared with the output on macOS 26 (kqueue.expected). */
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <spawn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/event.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/un.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include <TargetConditionals.h>
#if TARGET_OS_WATCH /* the watchOS SDK marks posix_spawn unavailable; the C library of the emulator has it */
extern int watch_posix_spawn(pid_t*, const char*, const posix_spawn_file_actions_t*, const posix_spawnattr_t*,
                             char* const[], char* const[]) __asm__("_posix_spawn");
#define posix_spawn watch_posix_spawn
#endif

extern char** environ;

static const struct timespec zero = {0, 0};

static void show(const char* what, int n, const struct kevent* ev) {
  printf("%s: %d", what, n);

  for (int i = 0; i < n; i++) {
    printf(" [filter %d flags 0x%x fflags 0x%x data %ld udata %ld]", ev[i].filter, ev[i].flags, ev[i].fflags,
           (long)ev[i].data, (long)(intptr_t)ev[i].udata);
  }

  if (n < 0)
    printf(" errno %d", errno);

  printf("\n");
}

static int poll1(int kq, const char* what, const struct timespec* ts) {
  struct kevent ev[4];
  int n = kevent(kq, NULL, 0, ev, 4, ts);
  show(what, n, ev);
  return n;
}

static int change(int kq, uintptr_t ident, int filter, int flags, unsigned fflags, intptr_t data, intptr_t udata) {
  struct kevent ch;
  EV_SET(&ch, ident, filter, flags, fflags, data, (void*)udata);
  return kevent(kq, &ch, 1, NULL, 0, NULL);
}

static double now(void) {
  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return ts.tv_sec + ts.tv_nsec / 1e9;
}

static void pipes(void) {
  int kq = kqueue(), p[2];
  struct kevent ch[2];

  pipe(p);
  EV_SET(&ch[0], p[0], EVFILT_READ, EV_ADD, 0, 0, (void*)11);
  EV_SET(&ch[1], p[1], EVFILT_WRITE, EV_ADD, 0, 0, (void*)12);
  printf("pipe add: %d\n", kevent(kq, ch, 2, NULL, 0, NULL));
  struct kevent ev[4];
  int n = kevent(kq, NULL, 0, ev, 4, &zero);
  printf("pipe empty: %d filter %d data>0 %d\n", n, n > 0 ? ev[0].filter : 0, n > 0 && ev[0].data > 0);
  change(kq, p[1], EVFILT_WRITE, EV_DELETE, 0, 0, 0);
  poll1(kq, "pipe nothing", &zero);
  write(p[1], "hello", 5);
  poll1(kq, "pipe 5 bytes", &zero);
  poll1(kq, "pipe again", &zero);
  char b[8];
  read(p[0], b, 2);
  poll1(kq, "pipe 3 left", &zero);
  close(p[1]);
  poll1(kq, "pipe writer closed", &zero);
  read(p[0], b, 3);
  poll1(kq, "pipe drained", &zero);
  close(p[0]);
  printf("deleted with close: %d errno %d\n", change(kq, p[0], EVFILT_READ, EV_DELETE, 0, 0, 0), errno);

  /* A write end whose reader is gone. */
  pipe(p);
  close(p[0]);
  change(kq, p[1], EVFILT_WRITE, EV_ADD, 0, 0, 13);
  n = kevent(kq, NULL, 0, ev, 4, &zero);
  printf("pipe reader closed: %d flags 0x%x\n", n, n > 0 ? ev[0].flags : 0);
  close(p[1]);

  /* EV_CLEAR: reported again only when more data arrives. */
  pipe(p);
  change(kq, p[0], EVFILT_READ, EV_ADD | EV_CLEAR, 0, 0, 14);
  write(p[1], "ab", 2);
  poll1(kq, "clear first", &zero);
  poll1(kq, "clear second", &zero);
  write(p[1], "c", 1);
  poll1(kq, "clear more", &zero);
  read(p[0], &ch[0], 1);
  poll1(kq, "clear after a read", &zero);
  close(p[0]);
  close(p[1]);
  close(kq);
}

static void flags(void) {
  int kq = kqueue(), p[2];
  struct kevent ch[3], ev[4];

  pipe(p);
  write(p[1], "x", 1);

  change(kq, p[0], EVFILT_READ, EV_ADD | EV_ONESHOT, 0, 0, 21);
  poll1(kq, "oneshot", &zero);
  poll1(kq, "oneshot gone", &zero);
  printf("oneshot delete: %d errno %d\n", change(kq, p[0], EVFILT_READ, EV_DELETE, 0, 0, 0), errno);

  change(kq, p[0], EVFILT_READ, EV_ADD | EV_DISPATCH, 0, 0, 22);
  poll1(kq, "dispatch", &zero);
  poll1(kq, "dispatch disabled", &zero);
  change(kq, p[0], EVFILT_READ, EV_ENABLE, 0, 0, 0);
  poll1(kq, "dispatch enabled", &zero);
  change(kq, p[0], EVFILT_READ, EV_DELETE, 0, 0, 0);

  change(kq, p[0], EVFILT_READ, EV_ADD | EV_DISABLE, 0, 0, 23);
  poll1(kq, "added disabled", &zero);
  change(kq, p[0], EVFILT_READ, EV_ENABLE, 0, 0, 0);
  poll1(kq, "enabled", &zero);
  change(kq, p[0], EVFILT_READ, EV_ADD, 0, 0, 24);
  poll1(kq, "udata changed", &zero);
  change(kq, p[0], EVFILT_READ, EV_DISABLE, 0, 0, 0);
  poll1(kq, "disabled", &zero);
  change(kq, p[0], EVFILT_READ, EV_DELETE, 0, 0, 0);

  /* Errors of the change list: in the event list where there is room, else the result of kevent. */
  EV_SET(&ch[0], p[0], EVFILT_READ, EV_DELETE, 0, 0, (void*)31);
  EV_SET(&ch[1], 1000, EVFILT_READ, EV_ADD, 0, 0, (void*)32);
  EV_SET(&ch[2], p[0], EVFILT_READ, EV_ADD, 0, 0, (void*)33);
  int n = kevent(kq, ch, 3, ev, 4, &zero);
  show("errors", n, ev);
  change(kq, p[0], EVFILT_READ, EV_DELETE, 0, 0, 0);
  n = kevent(kq, ch, 3, ev, 1, &zero);
  show("errors room 1", n, ev);
  change(kq, p[0], EVFILT_READ, EV_DELETE, 0, 0, 0);
  n = kevent(kq, ch, 3, NULL, 0, &zero);
  printf("errors no room: %d errno %d\n", n, errno);
  change(kq, p[0], EVFILT_READ, EV_DELETE, 0, 0, 0);
  EV_SET(&ch[0], p[0], EVFILT_READ, EV_ADD | EV_RECEIPT, 0, 0, (void*)34);
  EV_SET(&ch[1], p[0], -77, EV_ADD, 0, 0, (void*)35);
  n = kevent(kq, ch, 2, ev, 4, &zero);
  show("receipt", n, ev);
  printf("bad kq: %d errno %d\n", kevent(p[0], NULL, 0, ev, 4, &zero), errno);
  errno = 0;
  printf("negative nevents: %d errno %d\n", kevent(kq, NULL, 0, ev, -1, &zero), errno);
  close(p[0]);
  close(p[1]);
  close(kq);
  printf("closed kq: %d errno %d\n", kevent(kq, NULL, 0, ev, 4, &zero), errno);
}

static void sockets(void) {
  int kq = kqueue(), s[2];
  struct kevent ev[4];

  socketpair(AF_UNIX, SOCK_STREAM, 0, s);
  change(kq, s[0], EVFILT_READ, EV_ADD, 0, 0, 41);
  poll1(kq, "socket empty", &zero);
  write(s[1], "0123456789", 10);
  poll1(kq, "socket 10 bytes", &zero);
  change(kq, s[1], EVFILT_WRITE, EV_ADD, 0, 0, 42);
  int n = kevent(kq, NULL, 0, ev, 4, &zero);
  printf("socket writable: %d data>0 %d\n", n, n == 2 && ev[1].data > 0);
  change(kq, s[1], EVFILT_WRITE, EV_DELETE, 0, 0, 0);
  shutdown(s[1], SHUT_WR);
  poll1(kq, "socket shutdown", &zero);
  close(s[1]);
  close(s[0]);

  /* A listening socket: data is the number of connections that wait. */
  int ls = socket(AF_UNIX, SOCK_STREAM, 0);
  struct sockaddr_un a;
  memset(&a, 0, sizeof a);
  a.sun_family = AF_UNIX;
  snprintf(a.sun_path, sizeof a.sun_path, "/tmp/kq-%d.sock", (int)getpid());
  unlink(a.sun_path);
  bind(ls, (struct sockaddr*)&a, sizeof a);
  listen(ls, 4);
  change(kq, ls, EVFILT_READ, EV_ADD, 0, 0, 43);
  poll1(kq, "listen none", &zero);
  int c1 = socket(AF_UNIX, SOCK_STREAM, 0), c2 = socket(AF_UNIX, SOCK_STREAM, 0);
  connect(c1, (struct sockaddr*)&a, sizeof a);
  connect(c2, (struct sockaddr*)&a, sizeof a);
  n = kevent(kq, NULL, 0, ev, 4, &zero);
  printf("listen two: %d data>=1 %d\n", n, n == 1 && ev[0].data >= 1);
  close(c1);
  close(c2);
  close(ls);

  /* A non-blocking connect that fails: EVFILT_WRITE with EV_EOF, and SO_ERROR still has the error. */
  change(kq, ls, EVFILT_READ, EV_DELETE, 0, 0, 0);
  int c = socket(AF_UNIX, SOCK_STREAM, 0);
  fcntl(c, F_SETFL, O_NONBLOCK);
  int r = connect(c, (struct sockaddr*)&a, sizeof a);
  printf("connect to nothing: %d errno %d\n", r, errno);
  unlink(a.sun_path);
  c1 = socket(AF_INET, SOCK_STREAM, 0);
  struct sockaddr_in in;
  memset(&in, 0, sizeof in);
  in.sin_family = AF_INET;
  in.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  socklen_t inlen = sizeof in;
  bind(c1, (struct sockaddr*)&in, sizeof in);
  getsockname(c1, (struct sockaddr*)&in, &inlen);
  close(c1); /* nothing listens on the port now */
  c2 = socket(AF_INET, SOCK_STREAM, 0);
  fcntl(c2, F_SETFL, O_NONBLOCK);
  r = connect(c2, (struct sockaddr*)&in, sizeof in);
  printf("tcp connect: %d errno %d\n", r, errno);
  change(kq, c2, EVFILT_WRITE, EV_ADD, 0, 0, 44);
  struct timespec sec = {5, 0};
  n = kevent(kq, NULL, 0, ev, 4, &sec);
  printf("refused: %d eof %d\n", n, n == 1 && (ev[0].flags & EV_EOF) != 0);
  int err = 0;
  socklen_t elen = sizeof err;
  getsockopt(c2, SOL_SOCKET, SO_ERROR, &err, &elen);
  printf("SO_ERROR: %d\n", err);
  close(c);
  close(c2);
  close(kq);
}

static void files(void) {
  int kq = kqueue();
  char path[64];
  snprintf(path, sizeof path, "/tmp/kq-%d.txt", (int)getpid());
  int fd = open(path, O_RDWR | O_CREAT | O_TRUNC, 0644);
  write(fd, "0123456789", 10);
  lseek(fd, 4, SEEK_SET);
  change(kq, fd, EVFILT_READ, EV_ADD, 0, 0, 51);
  poll1(kq, "file at 4 of 10", &zero);
  lseek(fd, 0, SEEK_END);
  poll1(kq, "file at end", &zero);
  change(kq, fd, EVFILT_READ, EV_DELETE, 0, 0, 0);
  change(kq, fd, EVFILT_WRITE, EV_ADD, 0, 0, 52);
  poll1(kq, "file write", &zero);
  change(kq, fd, EVFILT_WRITE, EV_DELETE, 0, 0, 0);

  int vn = NOTE_DELETE | NOTE_WRITE | NOTE_EXTEND | NOTE_ATTRIB | NOTE_LINK | NOTE_RENAME;
  change(kq, fd, EVFILT_VNODE, EV_ADD | EV_CLEAR, vn, 0, 53);
  poll1(kq, "vnode nothing", &zero);
  write(fd, "ab", 2);
  poll1(kq, "vnode extend", &zero);
  pwrite(fd, "z", 1, 0);
  poll1(kq, "vnode write", &zero);
  fchmod(fd, 0600);
  poll1(kq, "vnode attrib", &zero);
  char p2[80];
  snprintf(p2, sizeof p2, "%s.2", path);
  link(path, p2);
  poll1(kq, "vnode link", &zero);
  unlink(p2);
  poll1(kq, "vnode unlink", &zero);
  snprintf(p2, sizeof p2, "%s.3", path);
  rename(path, p2);
  poll1(kq, "vnode rename", &zero);
  unlink(p2);
  poll1(kq, "vnode delete", &zero);
  close(fd);
  close(kq);
}

/* Whether COUNT expirations of a 10 ms timer fit a report made between LEAST and MOST seconds after its start. */
static int periods(long count, double least, double most) {
  return count >= (long)(least / 0.01) && count <= (long)(most / 0.01);
}

static void timers(void) {
  int kq = kqueue();
  struct kevent ev[4];
  static const struct {
    const char* name;
    unsigned fflags;
    intptr_t data;
  } units[] = {
      {"ms", 0, 30}, {"s", NOTE_SECONDS, 1}, {"us", NOTE_USECONDS, 30000}, {"ns", NOTE_NSECONDS, 30000000},
  };

  for (unsigned i = 0; i < sizeof units / sizeof units[0]; i++) {
    double t0 = now();
    change(kq, 1, EVFILT_TIMER, EV_ADD | EV_ONESHOT, units[i].fflags, units[i].data, 61);
    int n = kevent(kq, NULL, 0, ev, 4, NULL);
    double want = units[i].fflags == NOTE_SECONDS ? 1.0 : 0.03;
    printf("timer %s: %d flags 0x%x fflags 0x%x data %ld waited %d\n", units[i].name, n, ev[0].flags, ev[0].fflags,
           (long)ev[0].data, now() - t0 >= want * 0.9);
  }

  /* Periodic: the expirations since the last report. A loaded host may report late, so the counts are compared with
     the time that passed: the total is the number of periods of 10 ms from the start of the timer to the report. */
  double add0 = now();
  change(kq, 2, EVFILT_TIMER, EV_ADD, 0, 10, 62);
  double add1 = now();
  usleep(55000);
  double a0 = now();
  int n = kevent(kq, NULL, 0, ev, 4, &zero);
  double a1 = now();
  long first = (long)ev[0].data;
  printf("timer periodic: %d elapsed %d\n", n, n == 1 && periods(first, a0 - add1, a1 - add0));
  double b0 = now();
  n = kevent(kq, NULL, 0, ev, 4, NULL);
  double b1 = now();
  long next = (long)ev[0].data;
  printf("timer periodic next: %d elapsed %d\n", n, next >= 1 && periods(first + next, b0 - add1, b1 - add0));
  change(kq, 2, EVFILT_TIMER, EV_DELETE, 0, 0, 0);

  /* NOTE_ABSOLUTE: a time of the calendar clock, in microseconds (64 bits: kevent64). A kqueue takes either kevent
     or kevent64, so this is another one. */
  struct timeval tv;
  struct kevent64_s ch64, ev64;
  int kq64 = kqueue();
  gettimeofday(&tv, NULL);
  double t0 = now();
  EV_SET64(&ch64, 3, EVFILT_TIMER, EV_ADD, NOTE_ABSOLUTE | NOTE_USECONDS, tv.tv_sec * 1000000LL + tv.tv_usec + 40000,
           63, 0, 0);
  n = kevent64(kq64, &ch64, 1, &ev64, 1, 0, NULL);
  printf("timer absolute: %d flags 0x%x data %lld waited %d\n", n, ev64.flags, (long long)ev64.data,
         now() - t0 >= 0.03);
  printf("timer absolute after: %d\n", kevent64(kq64, NULL, 0, &ev64, 1, KEVENT_FLAG_IMMEDIATE, NULL));
  printf("kevent on a kevent64 queue: %d errno %d\n", kevent(kq64, NULL, 0, ev, 4, &zero), errno);
  close(kq64);

  /* A timeout of kevent itself. */
  struct timespec ts = {0, 50000000};
  t0 = now();
  n = kevent(kq, NULL, 0, ev, 4, &ts);
  printf("timeout: %d waited %d\n", n, now() - t0 >= 0.045);
  errno = 0;
  printf("negative timer: %d errno %d\n", change(kq, 4, EVFILT_TIMER, EV_ADD, 0, -1, 0), errno);
  close(kq);
}

static volatile sig_atomic_t handled;
static void on_usr2(int sig) {
  (void)sig;
  handled++;
}

static void signals(void) {
  int kq = kqueue();

  signal(SIGUSR1, SIG_IGN);
  change(kq, SIGUSR1, EVFILT_SIGNAL, EV_ADD, 0, 0, 71);
  poll1(kq, "signal none", &zero);
  raise(SIGUSR1);
  kill(getpid(), SIGUSR1);
  poll1(kq, "signal ignored twice", &zero);
  poll1(kq, "signal again", &zero);
  signal(SIGUSR2, on_usr2);
  change(kq, SIGUSR2, EVFILT_SIGNAL, EV_ADD, 0, 0, 72);
  kill(getpid(), SIGUSR2);
  poll1(kq, "signal handled", &zero);
  printf("handler ran: %d\n", (int)handled);
  errno = 0;
  printf("signal 0: %d errno %d\n", change(kq, 0, EVFILT_SIGNAL, EV_ADD, 0, 0, 0), errno);
  signal(SIGUSR1, SIG_DFL);
  signal(SIGUSR2, SIG_DFL);
  close(kq);
}

static void procs(void) {
  int kq = kqueue();
  struct kevent ev[4];
  const char* argv[] = {"sh", "-c", "sleep 0.2; exit 7", NULL};
  pid_t pid;

  posix_spawn(&pid, "/bin/sh", NULL, NULL, (char* const*)argv, environ);
  change(kq, pid, EVFILT_PROC, EV_ADD, NOTE_EXIT | NOTE_EXITSTATUS, 0, 81);
  int n = kevent(kq, NULL, 0, ev, 4, NULL);
  printf("proc exit: %d ident ok %d flags 0x%x fflags 0x%x data 0x%lx\n", n, n == 1 && ev[0].ident == (uintptr_t)pid,
         ev[0].flags, ev[0].fflags, (long)ev[0].data);
  int st;
  printf("still a zombie: %d status 0x%x\n", waitpid(pid, &st, 0) == pid, st);
  printf("proc gone: %d errno %d\n", change(kq, pid, EVFILT_PROC, EV_ADD, NOTE_EXIT, 0, 0), errno);
  close(kq);
}

static void user(void) {
  int kq = kqueue();

  change(kq, 9, EVFILT_USER, EV_ADD | EV_CLEAR, NOTE_FFCOPY | 0x11, 0, 91);
  poll1(kq, "user none", &zero);
  change(kq, 9, EVFILT_USER, 0, NOTE_TRIGGER, 0, 0);
  poll1(kq, "user trigger", &zero);
  poll1(kq, "user cleared", &zero);
  change(kq, 9, EVFILT_USER, 0, NOTE_FFOR | 0x6, 0, 0);
  change(kq, 9, EVFILT_USER, 0, NOTE_TRIGGER | NOTE_FFAND | 0x3, 0, 0);
  poll1(kq, "user ffand", &zero);
  change(kq, 10, EVFILT_USER, EV_ADD, 0, 0, 92);
  change(kq, 10, EVFILT_USER, 0, NOTE_TRIGGER, 0, 0);
  poll1(kq, "user level", &zero);
  poll1(kq, "user level again", &zero);
  close(kq);
}

struct waiter {
  int kq;
  int n;
  struct kevent ev;
};

static void* wait_thread(void* arg) {
  struct waiter* w = arg;
  w->n = kevent(w->kq, NULL, 0, &w->ev, 1, NULL);
  return NULL;
}

static void threads(void) {
  struct waiter w;
  pthread_t t;
  int p[2];

  w.kq = kqueue();
  change(w.kq, 5, EVFILT_USER, EV_ADD | EV_CLEAR, 0, 0, 101);
  pthread_create(&t, NULL, wait_thread, &w);
  usleep(50000);
  change(w.kq, 5, EVFILT_USER, 0, NOTE_TRIGGER, 0, 0);
  pthread_join(t, NULL);
  show("thread user", w.n, &w.ev);
  change(w.kq, 5, EVFILT_USER, EV_DELETE, 0, 0, 0);

  pipe(p);
  change(w.kq, p[0], EVFILT_READ, EV_ADD, 0, 0, 102);
  pthread_create(&t, NULL, wait_thread, &w);
  usleep(50000);
  write(p[1], "abc", 3);
  pthread_join(t, NULL);
  show("thread pipe", w.n, &w.ev);
  close(p[0]);
  close(p[1]);
  close(w.kq);
}

static void sixty_four(void) {
  int kq = kqueue(), p[2];
  struct kevent64_s ch, ev[2];

  pipe(p);
  write(p[1], "1234", 4);
  EV_SET64(&ch, p[0], EVFILT_READ, EV_ADD, 0, 0, 0x123456789abcULL, 5, 6);
  int n = kevent64(kq, &ch, 1, ev, 2, 0, NULL);
  printf("kevent64: %d filter %d flags 0x%x data %lld udata 0x%llx ext %llu %llu\n", n, ev[0].filter, ev[0].flags,
         (long long)ev[0].data, (unsigned long long)ev[0].udata, (unsigned long long)ev[0].ext[0],
         (unsigned long long)ev[0].ext[1]);
  read(p[0], &ch, 4);
  n = kevent64(kq, NULL, 0, ev, 2, KEVENT_FLAG_IMMEDIATE, NULL);
  printf("kevent64 immediate: %d\n", n);
  close(p[0]);
  close(p[1]);
  close(kq);
}

int main(void) {
  setvbuf(stdout, NULL, _IOLBF, 0);
  pipes();
  flags();
  sockets();
  files();
  timers();
  signals();
  procs();
  user();
  threads();
  sixty_four();
  printf("done\n");
  return 0;
}
