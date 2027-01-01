// open() with O_TRUNC and O_SHLOCK or O_EXLOCK empties the file only once it has the lock. A failed open leaves the file
// as it is.
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <sys/file.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

static const char *F = "open-lock-truncate.file", *O = "open-lock-truncate.other", *N = "open-lock-truncate.new",
                  *P = "open-lock-truncate.fifo";

#define CHECK(c)                                                                                                       \
  do {                                                                                                                 \
    if (!(c)) {                                                                                                        \
      printf("open-lock-truncate: line %d: %s (errno %d)\n", __LINE__, #c, errno);                                     \
      return 1;                                                                                                        \
    }                                                                                                                  \
  } while (0)

static void fill(const char *path) {
  int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
  (void)write(fd, "0123456789", 10);
  close(fd);
}

static long size(const char *path) {
  struct stat st;
  return stat(path, &st) ? -1 : (long)st.st_size;
}

// 0, or the errno of the open.
static int try_open(const char *path, int flags) {
  int fd = open(path, flags, 0644);
  if (fd < 0)
    return errno;
  close(fd);
  return 0;
}

// A child that holds the lock of F until it is told to stop, or for 'ms'. With
// green threads, the clock of a process jumps over its waits, but not while it
// has a child, so a child of the holder makes 'ms' take the time.
static pid_t hold(int *stop, int ms) {
  int ready[2], end[2];
  if (pipe(ready) || pipe(end))
    return -1;
  pid_t pid = fork();
  if (!pid) {
    close(end[1]);
    int idle[2] = {-1, -1};
    if (ms && !pipe(idle) && !fork()) {
      char c;
      close(idle[1]);
      close(ready[1]);
      (void)read(idle[0], &c, 1);
      _exit(0);
    }
    if (open(F, O_RDONLY | O_EXLOCK) < 0 || write(ready[1], "x", 1) != 1)
      _exit(1);
    if (ms) {
      usleep(ms * 1000);
      close(idle[1]);
      wait(0);
    } else {
      char c;
      (void)read(end[0], &c, 1);
    }
    _exit(0);
  }
  char c;
  close(ready[1]);
  (void)read(ready[0], &c, 1);
  close(ready[0]);
  close(end[0]);
  *stop = end[1];
  return pid;
}

static void nothing(int sig) { (void)sig; }

static int opened = -1, how;
static void *opener(void *arg) {
  opened = open(F, how | O_TRUNC | O_EXLOCK);
  return arg;
}

// Waits until an open of another thread has the number 'n', which was free: 0, or -1 if it does not get it. The probe
// takes the number for a moment, so it is rare.
static int await_taken(int n) {
  for (int i = 0; i < 200; i++) {
    usleep(50000);
    int fd = dup(0);
    close(fd);
    if (fd != n)
      return 0;
  }
  return -1;
}

static int keep, wanted;
static volatile int done;

static void *replacer(void *arg) {
  while (!done) {
    dup2(keep, wanted);
    close(wanted);
  }
  return arg;
}

int main(void) {
  alarm(60);
  int stop, status;
  pid_t holder;

  // held by another process
  fill(F);
  CHECK((holder = hold(&stop, 0)) > 0);
  CHECK(try_open(F, O_WRONLY | O_TRUNC | O_EXLOCK | O_NONBLOCK) == EWOULDBLOCK && size(F) == 10);
  CHECK(try_open(F, O_RDWR | O_TRUNC | O_SHLOCK | O_NONBLOCK) == EWOULDBLOCK && size(F) == 10);
  CHECK(try_open(F, O_RDONLY | O_TRUNC | O_SHLOCK | O_NONBLOCK) == EWOULDBLOCK && size(F) == 10);
  CHECK(try_open(F, O_WRONLY | O_CREAT | O_EXCL | O_TRUNC | O_EXLOCK | O_NONBLOCK) == EEXIST && size(F) == 10);
  struct sigaction sa = {0};
  sa.sa_handler = nothing;
  sigaction(SIGALRM, &sa, 0);
  ualarm(100000, 100000); // again, should the first come before the open waits
  CHECK(try_open(F, O_WRONLY | O_TRUNC | O_EXLOCK) == EINTR && size(F) == 10);
  ualarm(0, 0);
  signal(SIGALRM, SIG_DFL);
  alarm(60);
  close(stop);
  CHECK(waitpid(holder, &status, 0) == holder);

  // a blocking open: the file keeps its contents while it waits
  fill(F);
  CHECK((holder = hold(&stop, 0)) > 0);
  pthread_t waiting;
  how = O_WRONLY;
  int number = dup(0);
  close(number);
  CHECK(pthread_create(&waiting, 0, opener, 0) == 0);
  CHECK(!await_taken(number));
  CHECK(size(F) == 10);
  close(stop);
  CHECK(pthread_join(waiting, 0) == 0);
  CHECK(opened == number && size(F) == 0);
  close(opened);
  CHECK(waitpid(holder, &status, 0) == holder);

  // dup2 onto the number of the waiting open waits until that is done
  fill(F);
  fill(O);
  int other = open(O, O_RDONLY);
  int next = dup(other);
  close(next);
  CHECK((holder = hold(&stop, 300)) > 0);
  close(stop);
  pthread_t t;
  how = O_WRONLY;
  CHECK(pthread_create(&t, 0, opener, 0) == 0);
  CHECK(!await_taken(next));
  CHECK(dup2(other, next) == next);
  CHECK(pthread_join(t, 0) == 0);
  struct stat a, b;
  CHECK(opened == next && size(F) == 0 && size(O) == 10);
  CHECK(fstat(next, &a) == 0 && stat(O, &b) == 0 && a.st_ino == b.st_ino);
  close(next);
  close(other);
  CHECK(waitpid(holder, &status, 0) == holder);

  // a standard descriptor's number that the waiting open has got is not open
  fill(F);
  CHECK((holder = hold(&stop, 0)) > 0);
  int saved = dup(2);
  CHECK(close(2) == 0);
  how = O_RDONLY;
  CHECK(pthread_create(&t, 0, opener, 0) == 0);
  int taken = await_taken(2);
  char byte;
  long got = read(2, &byte, 1);
  int error = errno, flags = fcntl(2, F_GETFD);
  long at = lseek(2, 0, SEEK_CUR);
  close(stop);
  CHECK(pthread_join(t, 0) == 0);
  CHECK(opened == 2 && dup2(saved, 2) == 2);
  close(saved);
  CHECK(!taken && got == -1 && error == EBADF && flags == -1 && at == -1);
  CHECK(waitpid(holder, &status, 0) == holder);

  // the file that was opened is cut, not what its name is by then; a child of
  // a fork does not wait for the open of the parent
  for (int i = 0; i < 2; i++) {
    fill(F);
    next = dup(0);
    close(next);
    CHECK((holder = hold(&stop, 300)) > 0);
    close(stop);
    how = i ? O_RDONLY : O_RDWR;
    CHECK(pthread_create(&t, 0, opener, 0) == 0);
    CHECK(!await_taken(next));
    CHECK(close(next) == -1 && errno == EBADF);
    CHECK(rename(F, O) == 0);
    fill(F);
    pid_t child = fork();
    if (!child)
      _exit(dup2(1, next) == next ? 0 : 1);
    CHECK(waitpid(child, &status, 0) == child && status == 0);
    CHECK(pthread_join(t, 0) == 0);
    CHECK(opened == next && size(O) == 0 && size(F) == 10);
    close(next);
    CHECK(waitpid(holder, &status, 0) == holder);
  }

  // dup2 of another thread onto the number that the open is getting: the file
  // of that thread is not cut
  fill(F);
  fill(O);
  keep = open(O, O_RDWR);
  wanted = dup(keep);
  close(wanted);
  CHECK(pthread_create(&t, 0, replacer, 0) == 0);
  time_t end = time(0) + 4; // fewer rounds where they are slow, as on a small ARM board with green threads
  for (int i = 0; i < 20000 && size(O) == 10 && time(0) < end; i++) {
    int fd = open(F, O_RDWR | O_TRUNC | O_EXLOCK);
    if (fd >= 0)
      close(fd);
  }
  done = 1;
  CHECK(pthread_join(t, 0) == 0);
  CHECK(size(O) == 10);
  close(keep);

  // a private mapping keeps the contents
  fill(F);
  int mapped = open(F, O_RDONLY);
  const char *map = mmap(0, 10, PROT_READ, MAP_PRIVATE, mapped, 0);
  CHECK(map != MAP_FAILED);
  CHECK(try_open(F, O_WRONLY | O_TRUNC | O_EXLOCK) == 0 && size(F) == 0);
  CHECK(memcmp(map, "0123456789", 10) == 0);
  munmap((void *)map, 10);
  close(mapped);

  // free
  fill(F);
  CHECK(try_open(F, O_RDONLY | O_TRUNC | O_SHLOCK) == 0 && size(F) == 0);
  fill(F);
  CHECK(try_open(F, O_WRONLY | O_TRUNC | O_EXLOCK) == 0 && size(F) == 0);
  fill(F);
  CHECK(chmod(F, 0444) == 0);
  CHECK(getuid() == 0 || (try_open(F, O_RDONLY | O_TRUNC | O_SHLOCK) == EACCES && size(F) == 10));
  CHECK(chmod(F, 0644) == 0);
  unlink(N);
  CHECK(try_open(N, O_WRONLY | O_CREAT | O_TRUNC | O_EXLOCK) == 0 && size(N) == 0);
  unlink(N);
  CHECK(try_open(N, O_RDONLY | O_CREAT | O_TRUNC | O_SHLOCK) == 0 && size(N) == 0);

  // a read-only open creates a file that it could not empty afterwards, and
  // empties none that it may not write, not even an empty one
  const char *L = "open-lock-truncate.link";
  unlink(N);
  CHECK(open(N, O_RDONLY | O_CREAT | O_TRUNC | O_SHLOCK, 0444) >= 0 && size(N) == 0);
  CHECK(getuid() == 0 || (try_open(N, O_RDONLY | O_CREAT | O_TRUNC | O_SHLOCK | O_NONBLOCK) == EACCES));
  unlink(N);
  unlink(L);
  CHECK(symlink(N, L) == 0);
  CHECK(open(L, O_RDONLY | O_CREAT | O_TRUNC | O_EXLOCK, 0444) >= 0 && size(N) == 0);
  unlink(L);
  CHECK(try_open("/dev/null", O_WRONLY | O_TRUNC | O_EXLOCK | O_NONBLOCK) == 0);
  CHECK(try_open(".", O_RDONLY | O_TRUNC | O_SHLOCK) == EISDIR);
  unlink(P);
  CHECK(mkfifo(P, 0644) == 0);
  CHECK(try_open(P, O_RDWR | O_TRUNC | O_SHLOCK | O_NONBLOCK) == ENOTSUP);
  CHECK(try_open(P, O_RDWR | O_SHLOCK | O_NONBLOCK) == ENOTSUP);

  unlink(P);
  unlink(N);
  unlink(O);
  unlink(F);
  printf("open-lock-truncate: ok\n");
  return 0;
}
