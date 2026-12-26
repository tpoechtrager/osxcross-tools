//--- sig-nowait.c
/* Signals that arrive while a call runs that does not wait: a read or write of a regular file, and the calls of a
   socket with MSG_DONTWAIT. The call never fails with EINTR, also without SA_RESTART. Compared with macOS 27
   (sig-nowait.expected). */
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

static volatile sig_atomic_t hits;
static int file, sock[2];
static char buf[512];

static void on_alarm(int sig) {
  (void)sig;
  hits++;
}

static ssize_t call(int which) {
  struct iovec v = {buf, 1};
  struct msghdr h;

  memset(&h, 0, sizeof h);
  h.msg_iov = &v;
  h.msg_iovlen = 1;
  switch (which) {
    case 0:
      lseek(file, 0, SEEK_SET);
      return write(file, buf, sizeof buf);
    case 1:
      lseek(file, 0, SEEK_SET);
      return read(file, buf, sizeof buf);
    case 2:
      return recv(sock[0], buf, 1, MSG_DONTWAIT);
    case 3:
      return recvmsg(sock[0], &h, MSG_DONTWAIT);
    case 4:
      return send(sock[1], buf, 1, MSG_DONTWAIT);
    default:
      return sendmsg(sock[1], &h, MSG_DONTWAIT);
  }
}

int main(void) {
  static const char* const names[] = {"write", "read", "recv", "recvmsg", "send", "sendmsg"};
  struct itimerval timer = {{0, 500}, {0, 500}}, off = {{0, 0}, {0, 0}};
  struct sigaction a;
  char path[64];
  int i;

  snprintf(path, sizeof path, "/tmp/sig-nowait.%d", (int)getpid());
  file = open(path, O_RDWR | O_CREAT | O_TRUNC, 0600);
  unlink(path);
  if (file < 0 || socketpair(AF_UNIX, SOCK_DGRAM, 0, sock) != 0)
    return 1;
  memset(&a, 0, sizeof a);
  a.sa_handler = on_alarm;
  sigaction(SIGALRM, &a, 0);

  for (i = 0; i < 6; i++) {
    int interrupted = 0;

    hits = 0;
    setitimer(ITIMER_REAL, &timer, 0);
    while (hits < 100)
      if (call(i) < 0 && errno == EINTR)
        interrupted++;
    setitimer(ITIMER_REAL, &off, 0);
    printf("%s: %s\n", names[i], interrupted ? "EINTR" : "never EINTR");
  }
  return 0;
}
//--- sig-nowait.expected
write: never EINTR
read: never EINTR
recv: never EINTR
recvmsg: never EINTR
send: never EINTR
sendmsg: never EINTR
