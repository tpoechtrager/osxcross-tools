/* A send to a full datagram socket of the AF_UNIX family fails with ENOBUFS, also without O_NONBLOCK, as on macOS. */
#include <errno.h>
#include <sys/socket.h>
#include <sys/uio.h>
#include <unistd.h>

int main(void) {
  static char buf[512];
  struct iovec iov = {buf, sizeof buf};
  struct msghdr msg = {.msg_iov = &iov, .msg_iovlen = 1};
  int s[2], i;

  alarm(30);

  if (socketpair(AF_UNIX, SOCK_DGRAM, 0, s))
    return 1;

  for (i = 0; i < 100000 && send(s[0], buf, sizeof buf, 0) == sizeof buf; i++) {
  }

  if (i == 100000 || errno != ENOBUFS)
    return 2;

  if (write(s[0], buf, sizeof buf) != -1 || errno != ENOBUFS)
    return 3;

  if (writev(s[0], &iov, 1) != -1 || errno != ENOBUFS)
    return 4;

  if (sendmsg(s[0], &msg, 0) != -1 || errno != ENOBUFS)
    return 5;

  if (send(s[0], buf, sizeof buf, MSG_DONTWAIT) != -1 || errno != ENOBUFS)
    return 6;

  if (recv(s[1], buf, sizeof buf, 0) != sizeof buf || send(s[0], buf, sizeof buf, 0) != sizeof buf)
    return 7;

  return 0;
}
