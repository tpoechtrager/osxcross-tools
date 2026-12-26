/* A descriptor that is closed or replaced while another thread waits for it ends the wait as on macOS: accept with
   ECONNABORTED, read of a pipe with 0, write with EPIPE, the others with EBADF. poll waits on. */
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

enum { ACCEPT, READ_SOCKET, READ_PIPE, RECV, WRITE_PIPE, SELECT, REPLACED, POLL, KINDS };

static int kind, fd;
static long result;
static int error;

static void* waiter(void* arg) {
  static char buf[1 << 20];
  struct pollfd p = {fd, POLLIN, 0};
  fd_set set;

  (void)arg;
  errno = 0;

  switch (kind) {
    case ACCEPT:
      result = accept(fd, 0, 0);
      break;
    case RECV:
      result = recv(fd, buf, sizeof buf, 0);
      break;
    case WRITE_PIPE:
      result = write(fd, buf, 1); /* into the full pipe */
      break;
    case SELECT:
      FD_ZERO(&set);
      FD_SET(fd, &set);
      result = select(fd + 1, &set, 0, 0, 0);
      break;
    case POLL:
      result = poll(&p, 1, 1000);
      if (result)
        printf("revents %x\n", p.revents);
      break;
    default:
      result = read(fd, buf, sizeof buf);
  }

  error = errno;
  return 0;
}

int main(void) {
  static const struct {
    long result;
    int error;
  } want[KINDS] = {{-1, ECONNABORTED}, {-1, EBADF}, {0, 0}, {-1, EBADF}, {-1, EPIPE}, {-1, EBADF}, {-1, EBADF}, {0, 0}};
  int bad = 0;

  alarm(30);
  signal(SIGPIPE, SIG_IGN);

  for (kind = 0; kind < KINDS; kind++) {
    int s[2], p[2], other[2];
    struct sockaddr_un name = {.sun_family = AF_UNIX};
    pthread_t t;

    if (socketpair(AF_UNIX, SOCK_STREAM, 0, s) || pipe(p) || pipe(other))
      return 1;

    if (kind == ACCEPT) {
      snprintf(name.sun_path, sizeof name.sun_path, "close-waiting.%d", (int)getpid());
      unlink(name.sun_path);
      fd = socket(AF_UNIX, SOCK_STREAM, 0);

      if (bind(fd, (struct sockaddr*)&name, sizeof name) || listen(fd, 1))
        return 2;
    } else {
      fd = kind == READ_PIPE ? p[0] : kind == WRITE_PIPE ? p[1] : s[0];
    }

    if (kind == WRITE_PIPE) {
      fcntl(fd, F_SETFL, O_NONBLOCK);

      while (write(fd, "", 1) == 1) {
      }

      fcntl(fd, F_SETFL, 0);
    }

    if (pthread_create(&t, 0, waiter, 0))
      return 3;

    usleep(200000);

    if (kind == REPLACED ? dup2(other[0], fd) != fd : close(fd))
      return 4;

    pthread_join(t, 0);

    if (result != want[kind].result || (result < 0 && error != want[kind].error)) {
      printf("kind %d: %ld, errno %d\n", kind, result, error);
      bad = 1;
    }

    if (kind == ACCEPT)
      unlink(name.sun_path);

    close(s[0]), close(s[1]), close(p[0]), close(p[1]), close(other[0]), close(other[1]);
  }


  if (!bad)
    puts("ok");
  return bad;
}
