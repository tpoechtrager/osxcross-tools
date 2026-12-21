// Results and errno values of socket calls on the loopback and on AF_UNIX: socket arguments, bind, listen, accept,
// connect (also non-blocking), send and recv on unconnected and shut down sockets, shutdown, getsockname and
// getpeername, socket options, socketpair, datagrams with MSG_PEEK and truncation, and getaddrinfo errors. Nothing
// blocks. The expected values were measured on macOS 26. The exit code is the number of the first failed check.
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/un.h>
#include <unistd.h>

static int n, failed;
static char big[70000];
// V: the value of the call, -1 stays, other results are 0 (descriptors differ); X: the exact value.
#define V(x) ((long)(x) < 0 ? -1L : 0L)
#define T(call, ret, err) check(__LINE__, V(call), (ret), errno, (err))
#define X(call, ret, err) check(__LINE__, (long)(call), (ret), errno, (err))
static void check(int line, long got, long ret, int e, int err) {
  n++;
  if (getenv("PROBE")) {
    printf("%d %ld %d\n", n, got, got == -1 ? e : 0);
    errno = 0;
    return;
  }
  if (got != ret || (got == -1 && e != err)) {
    fprintf(stderr, "check %d failed, line %d: result %ld (want %ld), errno %d (want %d)\n", n, line, got, ret, e, err);
    if (!failed)
      failed = n;
  }
  errno = 0;
}

static void wait_in(int fd) {
  struct pollfd p = {fd, POLLIN, 0};
  poll(&p, 1, 2000);
}

static struct sockaddr_in loop(int port) {
  struct sockaddr_in a;
  memset(&a, 0, sizeof a);
  a.sin_len = sizeof a;
  a.sin_family = AF_INET;
  a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  a.sin_port = htons(port);
  return a;
}

static int port_of(int fd) {
  struct sockaddr_in a;
  socklen_t l = sizeof a;
  return getsockname(fd, (struct sockaddr*)&a, &l) == 0 ? ntohs(a.sin_port) : -1;
}

int main(void) {
  int s, t, c, v, fds[2];
  socklen_t l;
  char buf[64];
  struct sockaddr_in a = loop(0), b;
  struct sockaddr_un un;
  signal(SIGPIPE, SIG_IGN);
  errno = 0;

  // socket
  T(socket(99, SOCK_STREAM, 0), -1, EAFNOSUPPORT);
  T(socket(AF_INET, 99, 0), -1, EPROTONOSUPPORT);
  T(socket(AF_INET, SOCK_STREAM, 99), -1, EPROTONOSUPPORT);
  T(socket(AF_INET, SOCK_DGRAM, IPPROTO_TCP), -1, EPROTOTYPE);
  T(socket(AF_UNIX, SOCK_STREAM, 1), -1, EPROTONOSUPPORT);
  T(socket(AF_UNIX, SOCK_SEQPACKET, 0), -1, EPROTONOSUPPORT);
  T(socket(AF_INET, SOCK_RAW, IPPROTO_ICMP), -1, EPERM);
  T(socketpair(AF_INET, SOCK_STREAM, 0, fds), -1, EOPNOTSUPP);
  T(socketpair(AF_UNIX, SOCK_DGRAM, 0, fds), 0, 0);
  X(send(fds[0], "abc", 3, 0), 3, 0);
  X(recv(fds[1], buf, 2, 0), 2, 0);
  X(recv(fds[1], buf, 2, MSG_DONTWAIT), -1, EAGAIN);
  close(fds[0]);
  close(fds[1]);

  // not a socket, bad descriptor
  T(send(-1, "x", 1, 0), -1, EBADF);
  fds[0] = open("/dev/null", O_RDWR);
  T(bind(fds[0], (struct sockaddr*)&a, sizeof a), -1, ENOTSOCK);
  T(getsockopt(fds[0], SOL_SOCKET, SO_TYPE, &v, &(socklen_t){4}), -1, ENOTSOCK);
  T(shutdown(fds[0], SHUT_RD), -1, ENOTSOCK);
  T(getpeername(fds[0], (struct sockaddr*)&b, &(socklen_t){sizeof b}), -1, ENOTSOCK);
  close(fds[0]);

  // bind and listen
  s = socket(AF_INET, SOCK_STREAM, 0);
  T(bind(s, (struct sockaddr*)&a, 3), -1, EINVAL);
  struct sockaddr_in a6 = a;
  a6.sin_family = AF_INET6;
  T(bind(s, (struct sockaddr*)&a6, sizeof a6), -1, EAFNOSUPPORT);
  T(listen(s, 5), 0, 0);
  X(port_of(s) > 0, 1, 0);
  T(bind(s, (struct sockaddr*)&a, sizeof a), -1, EINVAL);
  int port = port_of(s);
  t = socket(AF_INET, SOCK_STREAM, 0);
  b = loop(port);
  T(bind(t, (struct sockaddr*)&b, sizeof b), -1, 48);
  T(listen(t, 1), 0, 0);
  close(t);
  X(fcntl(s, F_SETFL, O_NONBLOCK), 0, 0);
  T(accept(s, 0, 0), -1, EAGAIN);
  t = socket(AF_INET, SOCK_DGRAM, 0);
  T(listen(t, 1), -1, EOPNOTSUPP);
  T(accept(t, 0, 0), -1, EOPNOTSUPP);
  close(t);
  t = socket(AF_INET, SOCK_STREAM, 0);
  T(accept(t, 0, 0), -1, EINVAL);
  T(send(t, "x", 1, MSG_NOSIGNAL), -1, ENOTCONN);
  T(recv(t, buf, 1, 0), -1, ENOTCONN);
  T(shutdown(t, SHUT_RD), -1, ENOTCONN);
  T(shutdown(t, 7), -1, EINVAL);
  T(getpeername(t, (struct sockaddr*)&b, &(socklen_t){sizeof b}), -1, ENOTCONN);
  l = sizeof b;
  X(getsockname(t, (struct sockaddr*)&b, &l), 0, 0);
  X(b.sin_family == AF_INET && b.sin_len == sizeof b && b.sin_port == 0 && b.sin_addr.s_addr == 0 && l == sizeof b, 1, 0);

  // connect: blocking to a listener, twice, non-blocking to a closed port
  b = loop(port);
  T(connect(t, (struct sockaddr*)&b, 3), -1, EINVAL);
  T(connect(t, (struct sockaddr*)&b, sizeof b), 0, 0);
  T(connect(t, (struct sockaddr*)&b, sizeof b), -1, EISCONN);
  struct pollfd lp = {s, POLLIN, 0};
  X(poll(&lp, 1, 2000), 1, 0);
  c = accept(s, 0, 0);
  T(c, 0, 0);
  X(send(t, "hello", 5, 0), 5, 0);
  wait_in(c);
  X(recv(c, buf, 3, MSG_PEEK), 3, 0);
  X(recv(c, buf, 2, 0), 2, 0);
  X(ioctl(c, FIONREAD, &v), 0, 0);
  X(v, 3, 0);
  X(recv(c, buf, 10, MSG_DONTWAIT), 3, 0);
  X(shutdown(t, SHUT_WR), 0, 0);
  wait_in(c);
  X(recv(c, buf, 1, 0), 0, 0);
  T(send(t, "x", 1, MSG_NOSIGNAL), -1, EPIPE);
  X(send(c, "back", 4, 0), 4, 0);
  wait_in(t);
  X(recv(t, buf, 10, 0), 4, 0);
  close(c);
  close(t);
  close(s);
  s = socket(AF_INET, SOCK_STREAM, 0);
  bind(s, (struct sockaddr*)&a, sizeof a);
  port = port_of(s);
  close(s);
  s = socket(AF_INET, SOCK_STREAM, 0);
  fcntl(s, F_SETFL, O_NONBLOCK);
  b = loop(port);
  T(connect(s, (struct sockaddr*)&b, sizeof b), -1, 36);
  struct pollfd pf = {s, POLLOUT, 0};
  X(poll(&pf, 1, 2000), 1, 0);
  l = 4;
  X(getsockopt(s, SOL_SOCKET, SO_ERROR, &v, &l), 0, 0);
  X(v, 61, 0);
  X(getsockopt(s, SOL_SOCKET, SO_ERROR, &v, &l), 0, 0);
  X(v, 0, 0);
  close(s);

  // AF_UNIX
  snprintf(un.sun_path, sizeof un.sun_path, "/tmp/macho-emu-net-errno-%d.sock", (int)getpid());
  un.sun_family = AF_UNIX;
  un.sun_len = sizeof un;
  s = socket(AF_UNIX, SOCK_STREAM, 0);
  T(connect(s, (struct sockaddr*)&un, sizeof un), -1, ENOENT);
  T(bind(s, (struct sockaddr*)&un, sizeof un), 0, 0);
  t = socket(AF_UNIX, SOCK_STREAM, 0);
  T(bind(t, (struct sockaddr*)&un, sizeof un), -1, 48);
  T(connect(t, (struct sockaddr*)&un, sizeof un), -1, 61);
  close(t);
  struct stat st;
  X(stat(un.sun_path, &st) == 0 && S_ISSOCK(st.st_mode), 1, 0);
  T(listen(s, 1), 0, 0);
  l = sizeof un;
  struct sockaddr_un got;
  X(getsockname(s, (struct sockaddr*)&got, &l), 0, 0);
  X(got.sun_family == AF_UNIX && !strcmp(got.sun_path, un.sun_path), 1, 0);
  t = socket(AF_UNIX, SOCK_STREAM, 0);
  X(connect(t, (struct sockaddr*)&un, sizeof un), 0, 0);
  l = sizeof got;
  X(getpeername(t, (struct sockaddr*)&got, &l), 0, 0);
  X(!strcmp(got.sun_path, un.sun_path), 1, 0);
  close(t);
  close(s);
  unlink(un.sun_path);
  struct sockaddr_un longun;
  memset(&longun, 'a', sizeof longun);
  longun.sun_family = AF_UNIX;
  longun.sun_len = sizeof longun;
  s = socket(AF_UNIX, SOCK_STREAM, 0);
  T(bind(s, (struct sockaddr*)&longun, sizeof longun), -1, 48);
  close(s);

  // datagrams on the loopback
  s = socket(AF_INET, SOCK_DGRAM, 0);
  t = socket(AF_INET, SOCK_DGRAM, 0);
  a = loop(0);
  T(bind(s, (struct sockaddr*)&a, sizeof a), 0, 0);
  b = loop(port_of(s));
  X(sendto(t, "datagram", 8, 0, (struct sockaddr*)&b, sizeof b), 8, 0);
  struct sockaddr_in from;
  l = sizeof from;
  wait_in(s);
  X(recvfrom(s, buf, 3, MSG_PEEK, (struct sockaddr*)&from, &l), 3, 0);
  X(from.sin_family == AF_INET && from.sin_addr.s_addr == htonl(INADDR_LOOPBACK) && from.sin_port == htons(port_of(t)), 1, 0);
  struct iovec iov = {buf, 3};
  struct msghdr mh;
  memset(&mh, 0, sizeof mh);
  mh.msg_iov = &iov;
  mh.msg_iovlen = 1;
  X(recvmsg(s, &mh, 0), 3, 0);
  X((mh.msg_flags & MSG_TRUNC) != 0, 1, 0);
  X(recv(s, buf, 8, MSG_DONTWAIT), -1, EAGAIN);
  T(send(t, "x", 1, 0), -1, 39);
  X(connect(t, (struct sockaddr*)&b, sizeof b), 0, 0);
  X(send(t, "x", 1, 0), 1, 0);
  X(getpeername(t, (struct sockaddr*)&from, &(socklen_t){sizeof from}), 0, 0);
  T(sendto(t, "x", 1, 0, (struct sockaddr*)&b, sizeof b), -1, EISCONN);
  X(send(t, big, sizeof big, 0), -1, EMSGSIZE);
  close(s);
  close(t);

  // options
  s = socket(AF_INET, SOCK_STREAM, 0);
  l = 4;
  X(getsockopt(s, SOL_SOCKET, SO_TYPE, &v, &l), 0, 0);
  X(v == SOCK_STREAM && l == 4, 1, 0);
  T(getsockopt(s, SOL_SOCKET, 0x7777, &v, &l), -1, ENOPROTOOPT);
  T(getsockopt(s, 0x7777, SO_TYPE, &v, &l), -1, EINVAL);
  v = 1;
  T(setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &v, 2), -1, EINVAL);
  T(setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &v, 4), 0, 0);
  l = 4;
  v = 0;
  X(getsockopt(s, SOL_SOCKET, SO_REUSEADDR, &v, &l), 0, 0);
  X(v != 0, 1, 0);
  T(setsockopt(s, SOL_SOCKET, SO_TYPE, &v, 4), -1, ENOPROTOOPT);
  T(setsockopt(s, SOL_SOCKET, SO_ERROR, &v, 4), -1, ENOPROTOOPT);
  v = 1;
  T(setsockopt(s, IPPROTO_TCP, TCP_NODELAY, &v, 4), 0, 0);
  l = 4;
  v = 0;
  X(getsockopt(s, IPPROTO_TCP, TCP_NODELAY, &v, &l), 0, 0);
  X(v != 0, 1, 0);
  struct linger lg = {1, 5};
  T(setsockopt(s, SOL_SOCKET, SO_LINGER, &lg, sizeof lg), 0, 0);
  l = sizeof lg;
  memset(&lg, 0, sizeof lg);
  X(getsockopt(s, SOL_SOCKET, SO_LINGER, &lg, &l), 0, 0);
  X(lg.l_onoff != 0 && lg.l_linger == 5, 1, 0);
  l = 4;
  X(getsockopt(s, SOL_SOCKET, SO_SNDBUF, &v, &l), 0, 0);
  X(v > 0, 1, 0);
  l = 4;
  X(getsockopt(s, SOL_SOCKET, SO_RCVBUF, &v, &l), 0, 0);
  X(v > 0, 1, 0);
  close(s);

  // getaddrinfo
  struct addrinfo hints, *res = 0;
  memset(&hints, 0, sizeof hints);
  hints.ai_flags = AI_NUMERICHOST;
  hints.ai_socktype = SOCK_STREAM;
  X(getaddrinfo("not-an-ip-address", "80", &hints, &res), 8, 0);
  X(getaddrinfo("127.0.0.1", "80", &hints, &res), 0, 0);
  X(res->ai_family == AF_INET && res->ai_socktype == SOCK_STREAM && res->ai_addrlen == sizeof(struct sockaddr_in) && ((struct sockaddr_in*)res->ai_addr)->sin_port == htons(80) && res->ai_addr->sa_len == sizeof(struct sockaddr_in), 1, 0);
  freeaddrinfo(res);
  hints.ai_flags = AI_NUMERICHOST | AI_NUMERICSERV;
  X(getaddrinfo("127.0.0.1", "http", &hints, &res), 8, 0);
  hints.ai_flags = 0;
  hints.ai_family = 99;
  X(getaddrinfo("127.0.0.1", "80", &hints, &res), 5, 0);
  hints.ai_family = AF_INET;
  hints.ai_socktype = 99;
  X(getaddrinfo("127.0.0.1", "80", &hints, &res), 12, 0);
  memset(&hints, 0, sizeof hints);
  hints.ai_flags = AI_PASSIVE;
  hints.ai_family = AF_INET;
  hints.ai_socktype = SOCK_DGRAM;
  X(getaddrinfo(0, "9", &hints, &res), 0, 0);
  X(((struct sockaddr_in*)res->ai_addr)->sin_addr.s_addr == 0 && ((struct sockaddr_in*)res->ai_addr)->sin_port == htons(9), 1, 0);
  freeaddrinfo(res);
  X(getaddrinfo(0, 0, &hints, &res), 8, 0);
  X(strcmp(gai_strerror(EAI_NONAME), "nodename nor servname provided, or not known"), 0, 0);
  struct sockaddr_in lo = loop(80);
  char host[64], serv[16];
  X(getnameinfo((struct sockaddr*)&lo, sizeof lo, host, sizeof host, serv, sizeof serv, NI_NUMERICHOST | NI_NUMERICSERV), 0, 0);
  X(!strcmp(host, "127.0.0.1") && !strcmp(serv, "80"), 1, 0);
  X(inet_pton(AF_INET, "256.1.1.1", &lo.sin_addr), 0, 0);
  X(inet_pton(AF_INET, "1.2.3.4.5", &lo.sin_addr), 0, 0);
  X(inet_pton(99, "1.2.3.4", &lo.sin_addr), -1, EAFNOSUPPORT);
  X(inet_addr("1.2.3") == htonl(0x01020003), 1, 0);
  X(inet_aton("0x7f.1", &lo.sin_addr) && lo.sin_addr.s_addr == htonl(0x7f000001), 1, 0);

  if (!getenv("PROBE") && !failed)
    puts("net-errno: ok");
  return failed;
}
