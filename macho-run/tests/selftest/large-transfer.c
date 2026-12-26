/* Blocking transfers on sockets have no limit of 16 MB: send, recv with MSG_WAITALL, sendmsg and recvmsg with
   MSG_WAITALL move 40 MB in one call. */
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/uio.h>
#include <sys/wait.h>
#include <unistd.h>

#define CHECK(c)                                                                                   \
  do {                                                                                             \
    if (!(c)) {                                                                                    \
      fprintf(stderr, "large-transfer: line %d failed, errno %d\n", __LINE__, errno);              \
      return 1;                                                                                    \
    }                                                                                              \
  } while (0)

enum { SIZE = 40 << 20 };

int main(void) {
  int s[2], st;
  char* out = malloc(SIZE);
  char* in = malloc(SIZE);
  CHECK(out && in);
  alarm(100);

  for (int i = 0; i < SIZE; i++)
    out[i] = (char)(i * 5 + i / 65536);

  for (int msg = 0; msg < 2; msg++) {
    struct iovec o[2] = {{out, SIZE / 4}, {out + SIZE / 4, SIZE - SIZE / 4}};
    struct iovec r[2] = {{in, SIZE - SIZE / 4}, {in + SIZE - SIZE / 4, SIZE / 4}};
    struct msghdr mo, mi;

    memset(&mo, 0, sizeof mo);
    mo.msg_iov = o;
    mo.msg_iovlen = 2;
    mi = mo;
    mi.msg_iov = r;
    CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, s) == 0);
    pid_t pid = fork();
    CHECK(pid >= 0);

    if (!pid) {
      close(s[0]);
      ssize_t n = msg ? sendmsg(s[1], &mo, 0) : send(s[1], out, SIZE, 0);
      _exit(n != SIZE);
    }

    close(s[1]);
    memset(in, 0, SIZE);
    CHECK((msg ? recvmsg(s[0], &mi, MSG_WAITALL) : recv(s[0], in, SIZE, MSG_WAITALL)) == SIZE);
    CHECK(!memcmp(in, out, SIZE));
    CHECK(waitpid(pid, &st, 0) == pid && st == 0);
    close(s[0]);
  }

  CHECK(send(-1, out, 1, 0) == -1 && errno == EBADF);
  puts("ok");
  return 0;
}
