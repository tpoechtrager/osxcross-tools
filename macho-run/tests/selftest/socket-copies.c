// SO_NOSIGPIPE and the sides of shutdown() belong to the socket, so all copies of its descriptor share them. A socket
// that another program left open is a socket for the new one too.
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>

#define CHECK(c)                                                                                                       \
  do {                                                                                                                 \
    if (!(c)) {                                                                                                        \
      printf("socket-copies: line %d: %s (errno %d)\n", __LINE__, #c, errno);                                          \
      return 1;                                                                                                        \
    }                                                                                                                  \
  } while (0)

static int option(int fd) {
  int value = -1;
  socklen_t len = sizeof value;
  return getsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &value, &len) ? -1 : value != 0;
}

static int set(int fd, int value) { return setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &value, sizeof value); }

static int signals;
static void count(int sig) {
  (void)sig;
  signals++;
}

static int copy(int way, int fd) {
  return way == 0 ? dup(fd) : way == 1 ? dup2(fd, 100) : fcntl(fd, F_DUPFD, 50);
}

int main(int argc, char **argv) {
  if (argc > 2 && !strcmp(argv[1], "-inherited")) { // an unconnected TCP socket
    signal(SIGPIPE, count);
    CHECK(write(atoi(argv[2]), "x", 1) == -1 && errno == ENOTCONN && !signals);
    return 0;
  }

  signal(SIGPIPE, count);

  for (int way = 0; way < 3; way++) {
    int p[2];
    CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, p) == 0);
    int other = copy(way, p[0]);
    CHECK(other > 0);

    // set on one, seen and in effect on the other, and the other way round
    CHECK(set(p[0], 1) == 0 && option(other) == 1);
    CHECK(set(other, 0) == 0 && option(p[0]) == 0);
    CHECK(set(other, 1) == 0 && option(p[0]) == 1);

    // a side is shut once, whichever descriptor asks
    CHECK(shutdown(p[0], SHUT_WR) == 0);
    CHECK(shutdown(other, SHUT_WR) == -1 && errno == ENOTCONN);
    CHECK(shutdown(p[0], SHUT_WR) == -1 && errno == ENOTCONN);

    // the socket lives on in the copy
    close(p[0]);
    CHECK(option(other) == 1);
    CHECK(write(other, "x", 1) == -1 && errno == EPIPE && !signals);

    // a new socket under the numbers starts without both
    close(other);
    close(p[1]);
    int q[2];
    CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, q) == 0);
    CHECK(q[0] == p[0] && option(q[0]) == 0);
    CHECK(shutdown(q[0], SHUT_WR) == 0);
    close(q[0]);
    close(q[1]);
  }

  // an accepted socket starts with the option of the listening one and is then on its own
  int listener = socket(AF_INET, SOCK_STREAM, 0), client = socket(AF_INET, SOCK_STREAM, 0);
  struct sockaddr_in a = {0};
  a.sin_family = AF_INET;
  a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  socklen_t len = sizeof a;
  CHECK(set(listener, 1) == 0);
  CHECK(bind(listener, (struct sockaddr *)&a, len) == 0 && listen(listener, 1) == 0);
  CHECK(getsockname(listener, (struct sockaddr *)&a, &len) == 0);
  CHECK(connect(client, (struct sockaddr *)&a, len) == 0);
  int accepted = accept(listener, 0, 0);
  CHECK(accepted >= 0 && option(accepted) == 1);
  CHECK(set(accepted, 0) == 0 && option(listener) == 1);
  CHECK(set(accepted, 1) == 0 && set(listener, 0) == 0 && option(accepted) == 1);

  // inherited over exec
  int unconnected = socket(AF_INET, SOCK_STREAM, 0);
  char number[16];
  snprintf(number, sizeof number, "%d", unconnected);
  pid_t pid = fork();
  if (!pid) {
    execl(argv[0], argv[0], "-inherited", number, (char *)0);
    _exit(2);
  }
  int status;
  CHECK(waitpid(pid, &status, 0) == pid && status == 0);

  printf("socket-copies: ok\n");
  return 0;
}
