/* File descriptors, pipes, FIFOs and poll. */
//--- fd-getpath.c
// F_GETPATH works for files and fails with EBADF for pipes and sockets (libuv uses this to tell a FIFO from a pipe).
// The exit code is the number of the first check that fails.
#include <errno.h>
#include <fcntl.h>
#include <sys/param.h>
#include <sys/socket.h>
#include <unistd.h>

static int n;
#define CHECK(c) do { n++; if (!(c)) return n; } while (0)

int main(void) {
  char path[MAXPATHLEN];
  int p[2], s[2], fd;

  CHECK((fd = open("/dev/null", O_RDONLY)) >= 0);
  CHECK(fcntl(fd, F_GETPATH, path) == 0 && path[0] == '/');
  CHECK(pipe(p) == 0);
  CHECK(fcntl(p[0], F_GETPATH, path) == -1 && errno == EBADF);
  CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, s) == 0);
  CHECK(fcntl(s[0], F_GETPATH, path) == -1 && errno == EBADF);
  return 0;
}
//--- fd-upper-bits.c
/* A descriptor argument is an int: the upper half of a 64-bit register that carries it does not count. */
#include <stdint.h>
#include <stdio.h>
#include <unistd.h>

/* The libc functions, declared so that the whole register can be set. */
extern long wideDup2(uintptr_t from, uintptr_t to) __asm__("_dup2");
extern long wideWrite(uintptr_t fd, const void* buf, size_t n) __asm__("_write");
extern long wideLseek(uintptr_t fd, long long off, int whence) __asm__("_lseek");
extern long wideClose(uintptr_t fd) __asm__("_close");

static uintptr_t junk(int fd) {
#if UINTPTR_MAX > 0xffffffff
  return (uintptr_t)fd | (uintptr_t)0x5a5a5a5a << 32;
#else
  return fd;
#endif
}

int main(int argc, char** argv) {
  setvbuf(stdout, 0, _IONBF, 0);
  printf("dup2: %d\n", (int)wideDup2(junk(1), junk(2)));
  printf("write: %d\n", (int)wideWrite(junk(2), "x\n", 2));
  printf("dup2: %d\n", (int)wideDup2(junk(0), junk(20)));
  printf("close: %d\n", (int)wideClose(junk(20)));
  FILE* f = fopen(argv[0], "r");
  printf("lseek: %d\n", (int)wideLseek(junk(fileno(f)), 4, SEEK_SET));
  printf("close: %d\n", (int)wideClose(junk(2)));
  return 0;
}
//--- fd-upper-bits.expected
dup2: 2
x
write: 2
dup2: 20
close: 0
lseek: 4
close: 0
//--- fd-inflight.c
// Descriptors in flight in a socket count against the descriptor limit of a sender. The runtime must still
// map memory after the program has lowered its limit below their number. The exit code is the number of the
// first check that fails.
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <unistd.h>

static int n;
#define CHECK(c) do { n++; if (!(c)) return n; } while (0)
#define FDS 64

int main(int argc, char** argv) {
  int sv[2], fds[FDS];
  CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, sv) == 0);
  for (int i = 0; i < FDS; i++) fds[i] = sv[0];

  char c = 0;
  union {
    struct cmsghdr h;
    char buf[CMSG_SPACE(sizeof fds)];
  } ctl;
  struct iovec iov = {&c, 1};
  struct msghdr msg = {0};
  msg.msg_iov = &iov;
  msg.msg_iovlen = 1;
  msg.msg_control = ctl.buf;
  msg.msg_controllen = sizeof ctl.buf;
  struct cmsghdr* h = CMSG_FIRSTHDR(&msg);
  h->cmsg_level = SOL_SOCKET;
  h->cmsg_type = SCM_RIGHTS;
  h->cmsg_len = CMSG_LEN(sizeof fds);
  memcpy(CMSG_DATA(h), fds, sizeof fds);
  CHECK(sendmsg(sv[0], &msg, 0) == 1);

  struct rlimit rl;
  CHECK(getrlimit(RLIMIT_NOFILE, &rl) == 0);
  rl.rlim_cur = 32;
  CHECK(setrlimit(RLIMIT_NOFILE, &rl) == 0);

  int fd = open(argv[0], O_RDONLY);
  CHECK(fd >= 0);
  void* p = mmap(0, 1 << 20, PROT_READ, MAP_PRIVATE, fd, 0);
  CHECK(p != MAP_FAILED);
  void* q = mmap(0, 1 << 24, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
  CHECK(q != MAP_FAILED);
  *(char*)q = 1;

  return 0;
}
//--- fs-close-std.c
// close() of the standard descriptors: it succeeds once, the number is free for the next open, and a second
// close fails with EBADF. The exit code is the number of the first failed check.
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <unistd.h>

#define CHECK(n, c) do { if (!(c)) return n; } while (0)

int main(void) {
  int saved = dup(1);
  CHECK(1, saved > 2);
  CHECK(2, close(1) == 0);
  errno = 0;
  CHECK(3, close(1) == -1 && errno == EBADF);
  CHECK(4, write(1, "x", 1) == -1 && errno == EBADF);
  // The lowest free number is reused.
  CHECK(5, open("/dev/null", O_WRONLY) == 1);
  CHECK(6, write(1, "x", 1) == 1);
  CHECK(7, close(1) == 0);
  CHECK(8, dup2(saved, 1) == 1);
  CHECK(9, close(saved) == 0);
  // stdio: fclose(stdout) of a buffered stream reports success.
  CHECK(10, printf("") == 0);
  CHECK(11, fclose(stdout) == 0);
  int fd = open("/dev/null", O_RDONLY);
  CHECK(12, fd >= 0);
  CHECK(13, close(0) == 0);
  CHECK(14, close(2) == 0);
  errno = 0;
  CHECK(15, fcntl(2, F_GETFD) == -1 && errno == EBADF);
  return 0;
}
//--- fs-std-seek.c
// lseek, pread, pwrite, ftruncate, fchmod, F_GETPATH and stdio's ftell and fseek on the standard descriptors when
// they are files (a redirection such as pcre2grep -m with stdin from a file). The exit code is the number of the
// first failed check.
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define CHECK(n, c) do { if (!(c)) return n; } while (0)

int main(void) {
  char path[] = "/tmp/fs-std-seek.XXXXXX", buf[16], p[1024];
  int fd = mkstemp(path);

  CHECK(1, fd >= 0);
  CHECK(2, write(fd, "line1\nline2\nline3\n", 18) == 18);
  CHECK(3, dup2(fd, 0) == 0 && dup2(fd, 1) == 1);
  close(fd);

  CHECK(4, lseek(0, 0, SEEK_SET) == 0);
  CHECK(5, lseek(0, 0, SEEK_END) == 18);
  CHECK(6, lseek(1, 6, SEEK_SET) == 6);
  CHECK(7, pread(0, buf, 5, 12) == 5 && !memcmp(buf, "line3", 5));
  CHECK(8, pwrite(1, "LINE", 4, 6) == 4);
  CHECK(9, pread(0, buf, 5, 6) == 5 && !memcmp(buf, "LINE2", 5));
  CHECK(10, fchmod(0, 0600) == 0);
  CHECK(11, ftruncate(1, 12) == 0);
  CHECK(12, lseek(0, 0, SEEK_END) == 12);
  CHECK(13, fcntl(0, F_GETPATH, p) == 0 && strstr(p, "fs-std-seek.") != 0);

  // The way pcre2grep puts the file position back: ftell, read, fseek.
  CHECK(14, ftell(stdin) == 12 || fseek(stdin, 0, SEEK_SET) == 0);
  CHECK(15, fseek(stdin, 0, SEEK_SET) == 0 && ftell(stdin) == 0);
  CHECK(16, fread(buf, 1, 12, stdin) == 12);
  CHECK(17, fseek(stdin, 6, SEEK_SET) == 0 && ftell(stdin) == 6);
  CHECK(18, fflush(stdin) == 0 && lseek(0, 0, SEEK_CUR) == 6);
  unlink(path);
  return 0;
}
//--- open-limit.c
// open fails with EMFILE while the program has no descriptor left, also when another thread makes the loader open
// descriptors of its own meanwhile.
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/resource.h>
#include <unistd.h>

static volatile int stop;

static void* nothing(void* arg) {
  return arg;
}

static void* start_threads(void* arg) {
  while (!stop) {
    pthread_t t;
    if (pthread_create(&t, 0, nothing, 0) == 0)
      pthread_join(t, 0);
  }
  return arg;
}

int main(void) {
  struct rlimit r;
  int rounds = getenv("ROUNDS") ? atoi(getenv("ROUNDS")) : 100000, above = 0;
  pthread_t t;

  if (getrlimit(RLIMIT_NOFILE, &r))
    return 1;
  r.rlim_cur = 40;
  if (setrlimit(RLIMIT_NOFILE, &r))
    return 2;
  while (open("/dev/null", O_RDONLY) >= 0)
    ;
  if (errno != EMFILE)
    return 3;
  if (pthread_create(&t, 0, start_threads, 0))
    return 4;

  for (int i = 0; i < rounds; i++) {
    int fd = open("/dev/null", O_RDONLY);
    if (fd >= 0) {
      above++;
      close(fd);
    } else if (errno != EMFILE) {
      return 5;
    }
  }

  stop = 1;
  pthread_join(t, 0);
  if (above)
    fprintf(stderr, "%d of %d calls returned a descriptor above the limit\n", above, rounds);
  return above ? 6 : 0;
}
//--- pipe2.c
// pipe2 (macOS 27): the flags, the data and EINVAL for another flag. The exit code is the number of the first check
// that fails.
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>

extern int pipe2(int*, int) __attribute__((weak_import));

static int n;
#define CHECK(c) do { n++; if (!(c)) return n; } while (0)

int main(void) {
  int p[2];
  char c;

  CHECK(pipe2 != 0);
  CHECK(pipe2(p, O_CLOEXEC | O_NONBLOCK) == 0);
  CHECK((fcntl(p[0], F_GETFD) & FD_CLOEXEC) && (fcntl(p[1], F_GETFD) & FD_CLOEXEC));
  CHECK((fcntl(p[0], F_GETFL) & O_NONBLOCK) && (fcntl(p[1], F_GETFL) & O_NONBLOCK));
  CHECK(read(p[0], &c, 1) == -1 && errno == EAGAIN);
  CHECK(write(p[1], "x", 1) == 1 && read(p[0], &c, 1) == 1 && c == 'x');
  CHECK(pipe2(p, O_APPEND) == -1 && errno == EINVAL);
  return 0;
}
//--- pipe-writer-eof.c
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
//--- pipe-writer-eof.expected
fifo: 1 links: 0
open: 0
closed: 1 1
//--- poll-closed.c
/* poll() without a time limit returns at once for a closed descriptor. */
#include <poll.h>
#include <stdio.h>
#include <unistd.h>

int main(void) {
  int p[2];
  if (pipe(p))
    return 1;
  close(p[0]);
  close(p[1]);
  struct pollfd f = {p[0], POLLIN, 0};
  int n = poll(&f, 1, -1);
  printf("poll: %d %d\n", n, f.revents == POLLNVAL);
  return 0;
}
//--- poll-closed.expected
poll: 1 1
//--- poll-timeout.c
/* poll with a timeout on a pipe without data, while another thread runs: the call returns 0 after the timeout.
   Under Unicorn and green threads the loader lets the other threads run while poll waits. */
#include <poll.h>
#include <pthread.h>
#include <stdio.h>
#include <time.h>
#include <unistd.h>

static volatile int stop;

static void* busy(void* arg) {
  (void)arg;
  while (!stop)
    usleep(1000);
  return NULL;
}

static double now(void) {
  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return ts.tv_sec + ts.tv_nsec / 1e9;
}

int main(void) {
  int fds[2];
  pthread_t t;

  if (pipe(fds) || pthread_create(&t, NULL, busy, NULL))
    return 1;
  struct pollfd p = {.fd = fds[0], .events = POLLIN};
  double t0 = now();
  int r = poll(&p, 1, 200);
  double dt = now() - t0;
  stop = 1;
  pthread_join(t, NULL);
  printf("poll: %d, revents %d, waited %s\n", r, p.revents, dt >= 0.19 ? "at least the timeout" : "too short");
  return r == 0 && dt >= 0.19 ? 0 : 2;
}
//--- open-fifo.c
/* open() of a FIFO waits for the other end without stopping the other threads, and a signal ends the wait. */
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <sys/stat.h>
#include <unistd.h>

static char fifo[1024];

static void* reader(void* p) {
  char b[16];
  int fd = open(fifo, O_RDONLY);
  ssize_t n = read(fd, b, sizeof b);
  printf("read %zd\n", n);
  close(fd);
  return p;
}

static void onAlarm(int sig) {
}

int main(int argc, char** argv) {
  setvbuf(stdout, 0, _IONBF, 0);
  snprintf(fifo, sizeof fifo, "%s.fifo", argv[0]);
  unlink(fifo);
  if (mkfifo(fifo, 0600))
    return 1;
  pthread_t t;
  if (pthread_create(&t, 0, reader, 0))
    return 1;
  usleep(100000);
  int fd = open(fifo, O_WRONLY);
  write(fd, "abc", 3);
  close(fd);
  pthread_join(t, 0);
  struct sigaction sa = {0};
  sa.sa_handler = onAlarm;
  sigaction(SIGALRM, &sa, 0);
  alarm(1);
  fd = open(fifo, O_RDONLY);
  printf("alarm: %d %d\n", fd, errno);
  unlink(fifo);
  return 0;
}
//--- open-fifo.expected
read 3
alarm: -1 4
//--- opendir-fifo.c
/* opendir() of a FIFO or a regular file fails with ENOTDIR at once. The output is that of macOS 26. */
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <sys/stat.h>
#include <unistd.h>

int main(int argc, char** argv) {
  char fifo[1024];
  snprintf(fifo, sizeof fifo, "%s.fifo", argv[0]);
  unlink(fifo);
  if (mkfifo(fifo, 0600))
    return 1;
  errno = 0;
  DIR* d = opendir(fifo);
  printf("fifo: %d %d\n", d != 0, errno);
  errno = 0;
  d = opendir(argv[0]);
  printf("file: %d %d\n", d != 0, errno);
  unlink(fifo);
  return 0;
}
//--- opendir-fifo.expected
fifo: 0 20
file: 0 20
