// POSIX asynchronous I/O: aio_read, aio_write, aio_fsync, aio_suspend, aio_cancel, lio_listio and the signal of a
// completion. The exit code is the number of the first check that fails.
#include <aio.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/uio.h>
#include <sys/wait.h>
#include <unistd.h>

extern pid_t any_fork(void) __asm("_fork"); // watchOS and tvOS mark fork unavailable

// Only the macOS 27 SDK declares them.
extern int any_writev(struct aiocb*) __asm("_aio_writev");
extern int any_readv(struct aiocb*) __asm("_aio_readv");

static int n;
#define CHECK(c) do { n++; if (!(c)) { fprintf(stderr, "check %d failed: errno %d\n", n, errno); return n; } } while (0)

static volatile int signals;
static void handler(int s) { (void)s; signals++; }

static struct aiocb make(int fd, void* buf, size_t size, off_t offset) {
  struct aiocb cb;

  memset(&cb, 0, sizeof cb);
  cb.aio_fildes = fd;
  cb.aio_buf = buf;
  cb.aio_nbytes = size;
  cb.aio_offset = offset;
  return cb;
}

static int finish(struct aiocb* cb) {
  const struct aiocb* one = cb;

  while (aio_error(cb) == EINPROGRESS)
    if (aio_suspend(&one, 1, 0) && errno != EINTR)
      return -1;
  return aio_error(cb);
}

static int run(void) {
  char path[512], buf[64] = {0}, buf2[64] = {0};

  snprintf(path, sizeof path, "%s/aio-XXXXXX", getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp");
  int fd = mkstemp(path);
  CHECK(fd >= 0);
  unlink(path);

  struct aiocb w = make(fd, "hello, aio", 10, 3), r = make(fd, buf, 20, 0), s = make(fd, 0, 0, 0);

  CHECK(aio_write(&w) == 0);
  CHECK(aio_fsync(O_SYNC, &s) == 0); // waits for the write before it
  CHECK(finish(&s) == 0 && aio_error(&w) == 0);
  CHECK(aio_return(&s) == 0 && aio_return(&w) == 10);
  CHECK(aio_return(&w) == -1 && errno == EINVAL);
  CHECK(aio_error(&w) == -1 && errno == EINVAL);
  CHECK(aio_read(&r) == 0);
  CHECK(finish(&r) == 0 && aio_return(&r) == 13 && !memcmp(buf, "\0\0\0hello, aio", 13));
  CHECK(lseek(fd, 0, SEEK_CUR) == 0);

  char x[3] = {0}, y[4] = {0};
  struct iovec out[2] = {{"vec", 3}, {"tor!", 4}}, in[2] = {{x, 3}, {y, 4}};
  struct aiocb wv = make(fd, out, 2, 0), rv = make(fd, in, 2, 0);
  CHECK(any_writev(&wv) == 0 && finish(&wv) == 0 && aio_return(&wv) == 7);
  CHECK(any_readv(&rv) == 0 && finish(&rv) == 0 && aio_return(&rv) == 7);
  CHECK(!memcmp(x, "vec", 3) && !memcmp(y, "tor!", 4));
  CHECK(pwrite(fd, "\0\0\0hello, ", 10, 0) == 10);

  // Errors of the call.
  int p[2], sock[2], ro = open("/dev/null", O_RDONLY);
  struct aiocb e = make(1000, buf, 1, 0);
  CHECK(aio_read(&e) == -1 && errno == EAGAIN);
  e = make(ro, buf, 1, 0);
  CHECK(aio_write(&e) == -1 && errno == EAGAIN);
  e = make(fd, buf, 1, -1);
  CHECK(aio_read(&e) == -1 && errno == EAGAIN);
  CHECK(pipe(p) == 0 && socketpair(AF_UNIX, SOCK_STREAM, 0, sock) == 0);
  e = make(p[0], buf, 1, 0);
  CHECK(aio_read(&e) == -1 && errno == EAGAIN);
  e = make(sock[0], buf, 1, 0);
  CHECK(aio_read(&e) == -1 && errno == EAGAIN);
  e = make(fd, buf, 1, 0);
  e.aio_sigevent.sigev_notify = SIGEV_THREAD;
  CHECK(aio_read(&e) == -1 && errno == EAGAIN);
  CHECK(aio_fsync(12345, &s) == -1 && errno == EINVAL);
  CHECK(aio_cancel(1000, 0) == -1 && errno == EBADF);
  CHECK(aio_cancel(fd, 0) == AIO_ALLDONE);
  close(ro), close(p[0]), close(p[1]), close(sock[0]), close(sock[1]);

  // A signal for a completion.
  signal(SIGUSR1, handler);
  struct aiocb sig = make(fd, buf2, 5, 3);
  sig.aio_sigevent.sigev_notify = SIGEV_SIGNAL;
  sig.aio_sigevent.sigev_signo = SIGUSR1;
  CHECK(aio_read(&sig) == 0);
  while (!signals)
    usleep(1000);
  CHECK(aio_error(&sig) == 0 && aio_return(&sig) == 5 && !memcmp(buf2, "hello", 5));

  // lio_listio, waiting: a NULL entry, a LIO_NOP, a write and a read.
  struct aiocb a = make(fd, "AB", 2, 0), b = make(fd, buf, 4, 3), nop = make(1000, 0, 0, 0);
  struct aiocb* list[] = {&a, 0, &nop, &b};
  a.aio_lio_opcode = LIO_WRITE;
  b.aio_lio_opcode = LIO_READ;
  nop.aio_lio_opcode = LIO_NOP;
  CHECK(lio_listio(LIO_WAIT, list, 4, 0) == 0);
  CHECK(aio_return(&a) == 2 && aio_return(&b) == 4 && !memcmp(buf, "hell", 4));

  // An entry that cannot be queued reports its error.
  struct aiocb bad = make(1000, buf, 1, 0);
  struct aiocb* list2[] = {&bad, &b};
  bad.aio_lio_opcode = LIO_READ;
  CHECK(lio_listio(LIO_WAIT, list2, 2, 0) == -1 && errno == EIO);
  CHECK(aio_error(&bad) == EBADF && aio_return(&bad) == -1 && errno == EBADF && aio_return(&b) == 4);
  CHECK(lio_listio(7, list, 4, 0) == -1 && errno == EINVAL);
  CHECK(lio_listio(LIO_WAIT, list, AIO_LISTIO_MAX + 1, 0) == -1 && errno == EINVAL);

  // Without waiting, with one signal for the whole list.
  struct sigevent event = {0};
  event.sigev_notify = SIGEV_SIGNAL;
  event.sigev_signo = SIGUSR1;
  signals = 0;
  CHECK(lio_listio(LIO_NOWAIT, list, 4, &event) == 0);
  while (!signals)
    usleep(1000);
  usleep(20000);
  CHECK(signals == 1 && aio_return(&a) == 2 && aio_return(&b) == 4);

  // aio_suspend without a request: the timeout, or a signal.
  const struct aiocb* none[] = {0};
  struct timespec ts = {0, 20000000};
  CHECK(aio_suspend(none, 1, &ts) == -1 && errno == EAGAIN);
  CHECK(aio_suspend(none, 0, &ts) == -1 && errno == EINVAL);
  struct sigaction sa = {0};
  sa.sa_handler = handler;
  sigaction(SIGALRM, &sa, 0);
  ualarm(100000, 0);
  CHECK(aio_suspend(none, 1, 0) == -1 && errno == EINTR);

  // Many writes on one descriptor keep their order; some may still be canceled.
  enum { N = 32, SIZE = 256 * 1024 };
  static struct aiocb many[N];
  char* big[N];
  for (int i = 0; i < N; i++) {
    big[i] = malloc(SIZE);
    memset(big[i], 'a' + i % 26, SIZE);
    many[i] = make(fd, big[i], SIZE, 0);
    CHECK(aio_write(&many[i]) == 0);
  }
  int c = aio_cancel(fd, 0), canceled = 0, last = -1;
  CHECK(c == AIO_CANCELED || c == AIO_NOTCANCELED || c == AIO_ALLDONE);
  for (int i = 0; i < N; i++) {
    int err = finish(&many[i]);

    CHECK(err == 0 || err == ECANCELED);
    CHECK(aio_return(&many[i]) == (err ? -1 : SIZE));
    if (err)
      canceled++;
    else
      last = i;
  }
  CHECK(c != AIO_CANCELED || canceled);
  if (last >= 0) {
    char first;
    CHECK(pread(fd, &first, 1, 0) == 1 && first == 'a' + last % 26);
  }
  for (int i = 0; i < N; i++)
    free(big[i]);

  // The child of fork starts without requests and threads.
  CHECK(aio_write(&w) == 0);
  pid_t pid = any_fork();
  CHECK(pid >= 0);
  if (!pid) {
    struct aiocb again = make(fd, buf, 3, 0);
    _exit(aio_read(&again) == 0 && finish(&again) == 0 && aio_return(&again) == 3 ? 0 : 1);
  }
  int status;
  CHECK(waitpid(pid, &status, 0) == pid && WIFEXITED(status) && !WEXITSTATUS(status));
  CHECK(finish(&w) == 0 && aio_return(&w) == 10);
  close(fd);
  return 0;
}

static void* leaving(void* unused) {
  (void)unused;
  return 0;
}

int main(void) {
  int r = run();

  if (r)
    return r;
  // The threads of aio end when idle: the process ends with the last thread of the program.
  pthread_t t;
  pthread_create(&t, 0, leaving, 0);
  pthread_join(t, 0);
  pthread_exit(0);
}
