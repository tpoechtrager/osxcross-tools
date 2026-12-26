//--- libc-aio-darwin.c
/* What aio_read and aio_write accept, and what aio_error and aio_return say. libc-aio-darwin.expected is the output on
   macOS 26. */
#include <aio.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

static char buffer[16];

static struct aiocb make(int fd) {
  struct aiocb cb;

  memset(&cb, 0, sizeof cb);
  cb.aio_fildes = fd;
  cb.aio_buf = buffer;
  cb.aio_nbytes = 4;
  return cb;
}

/* The result of a submission, and of the request if it was accepted. */
static void result(const char* what, struct aiocb* cb, int r) {
  int e = r ? errno : 0;

  printf("%s: %d errno %d", what, r, e);

  if (!r) {
    const struct aiocb* list[1] = {cb};

    while (aio_error(cb) == EINPROGRESS)
      aio_suspend(list, 1, 0);
    printf(", error %d", aio_error(cb));
    errno = 0;
    ssize_t n = aio_return(cb);
    printf(" return %zd errno %d", n, n < 0 ? errno : 0);
  }

  printf("\n");
}

#define TRY(what, fd_, set, call)  \
  do {                             \
    struct aiocb cb = make(fd_);   \
    set;                           \
    errno = 0;                     \
    int r_ = call(&cb);            \
    result(what, &cb, r_);         \
  } while (0)

int main(void) {
  char name[32];
  int fds[2], socks[2], fd, ro, wo;

  setvbuf(stdout, 0, _IONBF, 0);
  snprintf(name, sizeof name, "aio-darwin.%d", (int)getpid());
  fd = open(name, O_RDWR | O_CREAT | O_TRUNC, 0600);
  write(fd, "0123456789", 10);
  ro = open(name, O_RDONLY);
  wo = open(name, O_WRONLY);
  unlink(name);
  pipe(fds);
  socketpair(AF_UNIX, SOCK_STREAM, 0, socks);
  write(fds[1], "pipe", 4);
  write(socks[1], "sock", 4);
  signal(SIGUSR1, SIG_IGN);

  TRY("read", fd, , aio_read);
  TRY("read pipe", fds[0], , aio_read);
  TRY("write pipe", fds[1], , aio_write);
  TRY("read socket", socks[0], , aio_read);
  TRY("write socket", socks[0], , aio_write);
  TRY("read /dev/null", open("/dev/null", O_RDWR), , aio_read);
  TRY("read directory", open(".", O_RDONLY), , aio_read);
  TRY("read bad fd", 999, , aio_read);
  TRY("read write only", wo, , aio_read);
  TRY("write read only", ro, , aio_write);
  TRY("negative offset", fd, cb.aio_offset = -1, aio_read);
  TRY("huge size", fd, cb.aio_nbytes = (size_t)-1, aio_read);
  TRY("size over int", fd, cb.aio_nbytes = (size_t)INT_MAX + 1, aio_read);
  TRY("size 0", fd, cb.aio_nbytes = 0, aio_read);
  TRY("reqprio -1", fd, cb.aio_reqprio = -1, aio_read);
  TRY("reqprio 100", fd, cb.aio_reqprio = 100, aio_read);
  TRY("offset past end", fd, cb.aio_offset = 100, aio_read);
  TRY("opcode ignored", fd, cb.aio_lio_opcode = 77, aio_read);

  /* Not 4 (SIGEV_KEVENT) and above: macOS 26.0 stopped responding while this was measured there. */
  for (int kind = -1; kind <= 3; kind++) {
    char what[32];
    snprintf(what, sizeof what, "notify %d", kind);
    TRY(what, fd, (cb.aio_sigevent.sigev_notify = kind, cb.aio_sigevent.sigev_signo = SIGUSR1), aio_read);
  }

  return 0;
}
//--- libc-aio-darwin.expected
read: 0 errno 0, error 0 return 4 errno 0
read pipe: -1 errno 35
write pipe: -1 errno 35
read socket: -1 errno 35
write socket: -1 errno 35
read /dev/null: 0 errno 0, error 0 return 0 errno 0
read directory: 0 errno 0, error 21 return 0 errno 0
read bad fd: -1 errno 35
read write only: -1 errno 35
write read only: -1 errno 35
negative offset: -1 errno 35
huge size: -1 errno 35
size over int: -1 errno 35
size 0: 0 errno 0, error 0 return 0 errno 0
reqprio -1: 0 errno 0, error 0 return 4 errno 0
reqprio 100: 0 errno 0, error 0 return 4 errno 0
offset past end: 0 errno 0, error 0 return 0 errno 0
opcode ignored: 0 errno 0, error 0 return 4 errno 0
notify -1: -1 errno 35
notify 0: 0 errno 0, error 0 return 4 errno 0
notify 1: 0 errno 0, error 0 return 4 errno 0
notify 2: -1 errno 35
notify 3: -1 errno 35
