/* Sockets through the host: AF_UNIX, TCP and UDP on the loopback, socket options, non-blocking connect, poll and
   select, sendmsg and recvmsg with SCM_RIGHTS, name resolution of localhost. A server thread answers while the main
   thread waits in a blocking call, so the threads of the loader must keep running. No network access beyond the
   loopback. Prints the line of the first check that fails. */
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <sys/un.h>
#include <unistd.h>

#ifndef MSG_NOSIGNAL /* the iPhoneOS 11.4 SDK lacks it; the value of later SDKs */
#define MSG_NOSIGNAL 0x80000
#endif

#define CHECK(c) do { if (!(c)) { printf("net: line %d: %s (errno %d)\n", __LINE__, #c, errno); return __LINE__; } } while (0)

static volatile int pipes;
static void on_pipe(int sig) { pipes++; }

/* The echo server: accepts one connection, reads a request, waits a moment and answers, then closes. */
struct server { int ls; int sleep_us; };

static void *serve(void *arg)
{
  struct server *s = arg;
  char buf[16];
  int c = accept(s->ls, 0, 0);
  if (c < 0) return (void *) 1;
  ssize_t n = recv(c, buf, sizeof buf, 0);
  if (n != 5 || memcmp(buf, "hello", 5)) return (void *) 2;
  usleep(s->sleep_us);
  if (send(c, "world", 5, 0) != 5) return (void *) 3;
  close(c);
  return 0;
}

static int tcp_echo(int family, const void *addr, socklen_t alen)
{
  struct sockaddr_storage ss;
  socklen_t len = sizeof ss;
  int ls = socket(family, SOCK_STREAM, 0);
  CHECK(ls >= 3);
  int one = 1;
  CHECK(setsockopt(ls, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one) == 0);
  CHECK(bind(ls, addr, alen) == 0);
  CHECK(listen(ls, 4) == 0);
  CHECK(getsockname(ls, (struct sockaddr *) &ss, &len) == 0);
  CHECK(ss.ss_family == family && ss.ss_len == alen && len == alen);
  struct server s = { ls, 20000 };
  pthread_t t;
  CHECK(pthread_create(&t, 0, serve, &s) == 0);
  int c = socket(family, SOCK_STREAM, 0);
  CHECK(c >= 3);
  CHECK(connect(c, (struct sockaddr *) &ss, len) == 0);
  struct sockaddr_storage peer;
  socklen_t plen = sizeof peer;
  CHECK(getpeername(c, (struct sockaddr *) &peer, &plen) == 0 && plen == alen && peer.ss_family == family);
  CHECK(send(c, "hello", 5, 0) == 5);
  char buf[16];
  CHECK(recv(c, buf, sizeof buf, 0) == 5 && !memcmp(buf, "world", 5)); /* waits for the thread */
  CHECK(recv(c, buf, sizeof buf, 0) == 0); /* the server closed */
  void *rc;
  CHECK(pthread_join(t, &rc) == 0 && rc == 0);
  close(c);
  close(ls);
  return 0;
}

static int check_errors(void)
{
  struct sockaddr_in a;
  int fds[2], err = 0;
  socklen_t elen = sizeof err;
  memset(&a, 0, sizeof a);
  a.sin_len = sizeof a;
  a.sin_family = AF_INET;
  a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  int s1 = socket(AF_INET, SOCK_STREAM, 0);
  CHECK(bind(s1, (struct sockaddr *) &a, sizeof a) == 0);
  socklen_t len = sizeof a;
  CHECK(getsockname(s1, (struct sockaddr *) &a, &len) == 0 && a.sin_port != 0);
  /* The same address twice. */
  int s3 = socket(AF_INET, SOCK_STREAM, 0);
  errno = 0;
  CHECK(bind(s3, (struct sockaddr *) &a, sizeof a) == -1 && errno == EADDRINUSE && EADDRINUSE == 48);
  CHECK(getsockopt(s3, SOL_SOCKET, SO_ERROR, &err, &elen) == 0 && err == 0);
  /* Nothing listens on the port: a connect is refused. macOS does not refuse while a socket is bound to the port
     (the SYN is dropped and connect waits for minutes), so the bound socket goes first. */
  close(s1);
  int s2 = socket(AF_INET, SOCK_STREAM, 0);
  errno = 0;
  CHECK(connect(s2, (struct sockaddr *) &a, sizeof a) == -1 && errno == ECONNREFUSED && ECONNREFUSED == 61);
  /* Not a socket, not a descriptor. */
  CHECK(pipe(fds) == 0);
  errno = 0;
  CHECK(getsockname(fds[0], (struct sockaddr *) &a, &len) == -1 && errno == ENOTSOCK && ENOTSOCK == 38);
  errno = 0;
  CHECK(send(999, "x", 1, 0) == -1 && errno == EBADF);
  errno = 0;
  CHECK(socket(99, SOCK_STREAM, 0) == -1 && errno == EAFNOSUPPORT && EAFNOSUPPORT == 47);
  errno = 0;
  CHECK(setsockopt(s3, SOL_SOCKET, 0x7777, &err, sizeof err) == -1 && errno == ENOPROTOOPT);
  close(s2); close(s3); close(fds[0]); close(fds[1]);
  return 0;
}

static int check_options(void)
{
  int s = socket(AF_INET, SOCK_STREAM, 0), v = 0;
  socklen_t l = sizeof v;
  CHECK(s >= 3);
  CHECK(getsockopt(s, SOL_SOCKET, SO_TYPE, &v, &l) == 0 && v == SOCK_STREAM && l == 4);
  v = 1;
  CHECK(setsockopt(s, SOL_SOCKET, SO_KEEPALIVE, &v, sizeof v) == 0);
  v = 0; l = sizeof v;
  CHECK(getsockopt(s, SOL_SOCKET, SO_KEEPALIVE, &v, &l) == 0 && v != 0);
  v = 1;
  CHECK(setsockopt(s, IPPROTO_TCP, TCP_NODELAY, &v, sizeof v) == 0);
  v = 0; l = sizeof v;
  CHECK(getsockopt(s, IPPROTO_TCP, TCP_NODELAY, &v, &l) == 0 && v != 0);
  v = 65536;
  CHECK(setsockopt(s, SOL_SOCKET, SO_RCVBUF, &v, sizeof v) == 0 && setsockopt(s, SOL_SOCKET, SO_SNDBUF, &v, sizeof v) == 0);
  v = 0; l = sizeof v;
  CHECK(getsockopt(s, SOL_SOCKET, SO_RCVBUF, &v, &l) == 0 && v >= 65536);
  v = 1;
  CHECK(setsockopt(s, SOL_SOCKET, SO_REUSEPORT, &v, sizeof v) == 0);
  v = 1;
  CHECK(setsockopt(s, SOL_SOCKET, SO_NOSIGPIPE, &v, sizeof v) == 0);
  v = 0; l = sizeof v;
  CHECK(getsockopt(s, SOL_SOCKET, SO_NOSIGPIPE, &v, &l) == 0 && v == 1);
  struct timeval tv = { 2, 500000 }, back;
  l = sizeof back;
  CHECK(setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv) == 0);
  /* Linux rounds the time up to its tick. */
  CHECK(getsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &back, &l) == 0 && l == sizeof back && back.tv_sec == 2 &&
        back.tv_usec >= 500000 && back.tv_usec <= 510000);
  struct linger lg = { 1, 3 }, lgb;
  l = sizeof lgb;
  CHECK(setsockopt(s, SOL_SOCKET, SO_LINGER, &lg, sizeof lg) == 0);
  CHECK(getsockopt(s, SOL_SOCKET, SO_LINGER, &lgb, &l) == 0 && lgb.l_onoff && lgb.l_linger == 3);
  close(s);
  s = socket(AF_INET6, SOCK_STREAM, 0);
  if (s >= 0) { /* a host without IPv6 has no AF_INET6 sockets */
    v = 1;
    CHECK(setsockopt(s, IPPROTO_IPV6, IPV6_V6ONLY, &v, sizeof v) == 0);
    v = 0; l = sizeof v;
    CHECK(getsockopt(s, IPPROTO_IPV6, IPV6_V6ONLY, &v, &l) == 0 && v == 1);
    close(s);
  }
  return 0;
}

static int check_udp(void)
{
  struct sockaddr_in a, from;
  socklen_t len = sizeof a, flen = sizeof from;
  char buf[16];
  memset(&a, 0, sizeof a);
  a.sin_len = sizeof a;
  a.sin_family = AF_INET;
  a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  int r = socket(AF_INET, SOCK_DGRAM, 0), s = socket(AF_INET, SOCK_DGRAM, 0);
  CHECK(bind(r, (struct sockaddr *) &a, sizeof a) == 0);
  CHECK(getsockname(r, (struct sockaddr *) &a, &len) == 0 && a.sin_port);
  CHECK(sendto(s, "datagram", 8, 0, (struct sockaddr *) &a, sizeof a) == 8);
  memset(&from, 0, sizeof from);
  CHECK(recvfrom(r, buf, sizeof buf, 0, (struct sockaddr *) &from, &flen) == 8 && !memcmp(buf, "datagram", 8));
  CHECK(flen == sizeof from && from.sin_family == AF_INET && from.sin_len == sizeof from && from.sin_addr.s_addr == htonl(INADDR_LOOPBACK));
  /* Nothing more is queued: a non-blocking receive reports EAGAIN of Darwin (35). */
  errno = 0;
  CHECK(recv(r, buf, sizeof buf, MSG_DONTWAIT) == -1 && errno == EAGAIN && EAGAIN == 35);
  /* MSG_PEEK leaves the datagram. */
  CHECK(sendto(s, "again", 5, 0, (struct sockaddr *) &a, sizeof a) == 5);
  CHECK(recv(r, buf, sizeof buf, MSG_PEEK) == 5);
  CHECK(recv(r, buf, sizeof buf, 0) == 5 && !memcmp(buf, "again", 5));
  close(r); close(s);
  return 0;
}

static int check_unix(void)
{
  char buf[16];
  int sv[2];
  CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, sv) == 0 && sv[0] >= 3 && sv[1] >= 3);
  CHECK(write(sv[0], "abc", 3) == 3);
  CHECK(read(sv[1], buf, sizeof buf) == 3 && !memcmp(buf, "abc", 3)); /* read and write work on sockets */
  /* dup of a socket is the same socket. */
  int d = dup(sv[0]);
  CHECK(d >= 3 && d != sv[0]);
  CHECK(send(d, "xyz", 3, 0) == 3);
  CHECK(recv(sv[1], buf, sizeof buf, 0) == 3 && !memcmp(buf, "xyz", 3));
  int nb = 0, avail = 0;
  CHECK(send(sv[0], "12345", 5, 0) == 5);
  CHECK(ioctl(sv[1], FIONREAD, &avail) == 0 && avail == 5);
  CHECK(recv(sv[1], buf, sizeof buf, 0) == 5);
  nb = 1;
  CHECK(ioctl(sv[1], FIONBIO, &nb) == 0);
  CHECK((fcntl(sv[1], F_GETFL) & O_NONBLOCK) != 0);
  errno = 0;
  CHECK(read(sv[1], buf, sizeof buf) == -1 && errno == EAGAIN);
  CHECK(fcntl(sv[1], F_SETFL, fcntl(sv[1], F_GETFL) & ~O_NONBLOCK) == 0);
  CHECK((fcntl(sv[1], F_GETFL) & O_NONBLOCK) == 0);
  /* The peer closes: EOF, and a send to the closed end is EPIPE (see below). */
  close(sv[0]);
  close(d);
  CHECK(read(sv[1], buf, sizeof buf) == 0);
  /* A send to the closed end is EPIPE and raises SIGPIPE, except with MSG_NOSIGNAL or SO_NOSIGPIPE. */
  signal(SIGPIPE, on_pipe);
  errno = 0;
  CHECK(send(sv[1], "x", 1, MSG_NOSIGNAL) == -1 && errno == EPIPE && pipes == 0);
  errno = 0;
  CHECK(send(sv[1], "x", 1, 0) == -1 && errno == EPIPE && pipes == 1);
  int on = 1;
  CHECK(setsockopt(sv[1], SOL_SOCKET, SO_NOSIGPIPE, &on, sizeof on) == 0);
  errno = 0;
  CHECK(send(sv[1], "x", 1, 0) == -1 && errno == EPIPE && pipes == 1);
  signal(SIGPIPE, SIG_DFL);
  close(sv[1]);

  /* A named socket: bind, listen, accept, connect. */
  struct sockaddr_un un, got;
  char path[64];
  snprintf(path, sizeof path, "/tmp/mrun-net-%d.sock", (int) getpid());
  unlink(path);
  memset(&un, 0, sizeof un);
  un.sun_family = AF_UNIX;
  strcpy(un.sun_path, path);
  un.sun_len = (unsigned char) (2 + strlen(path) + 1);
  int ls = socket(AF_UNIX, SOCK_STREAM, 0);
  CHECK(bind(ls, (struct sockaddr *) &un, sizeof un) == 0);
  CHECK(listen(ls, 1) == 0);
  struct server s = { ls, 10000 };
  pthread_t t;
  CHECK(pthread_create(&t, 0, serve, &s) == 0);
  int c = socket(AF_UNIX, SOCK_STREAM, 0);
  CHECK(connect(c, (struct sockaddr *) &un, sizeof un) == 0);
  socklen_t gl = sizeof got;
  CHECK(getsockname(ls, (struct sockaddr *) &got, &gl) == 0 && got.sun_family == AF_UNIX && !strcmp(got.sun_path, path));
  CHECK(send(c, "hello", 5, 0) == 5);
  CHECK(recv(c, buf, sizeof buf, 0) == 5 && !memcmp(buf, "world", 5));
  void *rc;
  CHECK(pthread_join(t, &rc) == 0 && rc == 0);
  close(c); close(ls);
  unlink(path);
  return 0;
}

static int check_poll(void)
{
  int sv[2];
  char buf[8];
  CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, sv) == 0);
  struct pollfd p[3];
  p[0].fd = sv[0]; p[0].events = POLLIN; p[0].revents = 0;
  p[1].fd = sv[1]; p[1].events = POLLOUT; p[1].revents = 0;
  p[2].fd = 999; p[2].events = POLLIN; p[2].revents = 0;
  CHECK(poll(p, 3, 0) == 2);
  CHECK(p[0].revents == 0 && p[1].revents == POLLOUT && p[2].revents == POLLNVAL);
  p[1].fd = -1;
  p[2].fd = -1;
  /* Nothing to read: the timeout ends the wait. */
  struct timeval t0, t1;
  gettimeofday(&t0, 0);
  CHECK(poll(p, 1, 100) == 0);
  gettimeofday(&t1, 0);
  long ms = (t1.tv_sec - t0.tv_sec) * 1000 + (t1.tv_usec - t0.tv_usec) / 1000;
  CHECK(ms >= 90 && ms < 5000);
  CHECK(write(sv[1], "x", 1) == 1);
  CHECK(poll(p, 1, 1000) == 1 && p[0].revents == POLLIN);
  fd_set rd, wr;
  FD_ZERO(&rd); FD_ZERO(&wr);
  FD_SET(sv[0], &rd); FD_SET(sv[1], &wr);
  struct timeval tv = { 1, 0 };
  CHECK(select((sv[0] > sv[1] ? sv[0] : sv[1]) + 1, &rd, &wr, 0, &tv) == 2);
  CHECK(FD_ISSET(sv[0], &rd) && FD_ISSET(sv[1], &wr));
  CHECK(read(sv[0], buf, sizeof buf) == 1);
  FD_ZERO(&rd);
  FD_SET(sv[0], &rd);
  tv.tv_sec = 0; tv.tv_usec = 50000;
  CHECK(select(sv[0] + 1, &rd, 0, 0, &tv) == 0 && !FD_ISSET(sv[0], &rd));
  /* A peer that closes makes the descriptor readable (EOF). */
  close(sv[1]);
  p[0].revents = 0;
  CHECK(poll(p, 1, 1000) == 1 && (p[0].revents & (POLLIN | POLLHUP)));
  close(sv[0]);
  return 0;
}

/* A non-blocking connect to a listening socket, completed through poll. */
static int check_nonblocking_connect(void)
{
  struct sockaddr_in a;
  socklen_t len = sizeof a;
  memset(&a, 0, sizeof a);
  a.sin_len = sizeof a;
  a.sin_family = AF_INET;
  a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  int ls = socket(AF_INET, SOCK_STREAM, 0);
  CHECK(bind(ls, (struct sockaddr *) &a, sizeof a) == 0 && listen(ls, 1) == 0);
  CHECK(getsockname(ls, (struct sockaddr *) &a, &len) == 0);
  int c = socket(AF_INET, SOCK_STREAM, 0);
  CHECK(fcntl(c, F_SETFL, O_NONBLOCK) == 0);
  int r = connect(c, (struct sockaddr *) &a, sizeof a);
  CHECK(r == 0 || (r == -1 && errno == EINPROGRESS && EINPROGRESS == 36));
  struct pollfd p = { c, POLLOUT, 0 };
  CHECK(poll(&p, 1, 2000) == 1 && (p.revents & POLLOUT));
  int err = -1;
  socklen_t el = sizeof err;
  CHECK(getsockopt(c, SOL_SOCKET, SO_ERROR, &err, &el) == 0 && err == 0);
  int s = accept(ls, 0, 0);
  CHECK(s >= 3);
  CHECK(write(c, "ok", 2) == 2);
  char buf[4];
  CHECK(recv(s, buf, sizeof buf, 0) == 2 && !memcmp(buf, "ok", 2));
  CHECK(shutdown(c, SHUT_WR) == 0);
  CHECK(recv(s, buf, sizeof buf, 0) == 0);
  close(s); close(c); close(ls);
  return 0;
}

/* sendmsg and recvmsg: two buffers, an address, and a descriptor in a SCM_RIGHTS message. */
static int check_msg(void)
{
  int sv[2], pp[2];
  CHECK(socketpair(AF_UNIX, SOCK_DGRAM, 0, sv) == 0 && pipe(pp) == 0);
  char one[] = "ab", two[] = "cde";
  struct iovec iov[2] = { { one, 2 }, { two, 3 } };
  union { struct cmsghdr h; char b[CMSG_SPACE(sizeof(int))]; } u;
  struct msghdr m;
  memset(&m, 0, sizeof m);
  memset(&u, 0, sizeof u);
  m.msg_iov = iov;
  m.msg_iovlen = 2;
  m.msg_control = u.b;
  m.msg_controllen = sizeof u.b;
  struct cmsghdr *c = CMSG_FIRSTHDR(&m);
  c->cmsg_level = SOL_SOCKET;
  c->cmsg_type = SCM_RIGHTS;
  c->cmsg_len = CMSG_LEN(sizeof(int));
  memcpy(CMSG_DATA(c), &pp[0], sizeof(int));
  CHECK(sendmsg(sv[0], &m, 0) == 5);
  char r1[3], r2[8];
  struct iovec riov[2] = { { r1, 3 }, { r2, 8 } };
  union { struct cmsghdr h; char b[CMSG_SPACE(sizeof(int))]; } ru;
  struct msghdr rm;
  memset(&rm, 0, sizeof rm);
  memset(&ru, 0, sizeof ru);
  rm.msg_iov = riov;
  rm.msg_iovlen = 2;
  rm.msg_control = ru.b;
  rm.msg_controllen = sizeof ru.b;
  CHECK(recvmsg(sv[1], &rm, 0) == 5);
  CHECK(!memcmp(r1, "abc", 3) && !memcmp(r2, "de", 2));
  struct cmsghdr *rc = CMSG_FIRSTHDR(&rm);
  CHECK(rc && rc->cmsg_level == SOL_SOCKET && rc->cmsg_type == SCM_RIGHTS && rc->cmsg_len == CMSG_LEN(sizeof(int)));
  CHECK(rm.msg_controllen == CMSG_LEN(sizeof(int)) || rm.msg_controllen == CMSG_SPACE(sizeof(int)));
  int got;
  memcpy(&got, CMSG_DATA(rc), sizeof got);
  CHECK(got >= 3 && got != pp[0]);
  CHECK(write(pp[1], "via-pipe", 8) == 8);
  char buf[16];
  CHECK(read(got, buf, sizeof buf) == 8 && !memcmp(buf, "via-pipe", 8)); /* the received descriptor is the pipe */
  close(got); close(pp[0]); close(pp[1]); close(sv[0]); close(sv[1]);
  return 0;
}


/* A writer that fills the buffer of a socket while a thread reads: the writer must wait for the reader, and the
   reader for the writer, without stopping each other. */
#define BULK (1 << 20)
static void *drain(void *arg)
{
  int fd = *(int *) arg;
  static unsigned char buf[4096];
  unsigned long sum = 0;
  long total = 0;
  ssize_t n;
  while ((n = read(fd, buf, sizeof buf)) > 0) {
    for (ssize_t i = 0; i < n; i++) sum += buf[i];
    total += n;
  }
  return (void *) (total == BULK ? sum : 1);
}

static int check_bulk(void)
{
  int sv[2];
  static unsigned char chunk[8192];
  unsigned long want = 0;
  CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, sv) == 0);
  for (unsigned i = 0; i < sizeof chunk; i++) chunk[i] = (unsigned char) (i * 7 + 3);
  for (long done = 0; done < BULK; done += sizeof chunk)
    for (unsigned i = 0; i < sizeof chunk; i++) want += chunk[i];
  pthread_t t;
  CHECK(pthread_create(&t, 0, drain, &sv[1]) == 0);
  for (long done = 0; done < BULK;) {
    ssize_t n = write(sv[0], chunk, sizeof chunk);
    CHECK(n > 0);
    done += n;
    if (n < (ssize_t) sizeof chunk) { /* a short write: send the rest */
      CHECK(send(sv[0], chunk + n, sizeof chunk - n, 0) == (ssize_t) (sizeof chunk - n));
      done += sizeof chunk - n;
    }
  }
  close(sv[0]);
  void *sum;
  CHECK(pthread_join(t, &sum) == 0 && (unsigned long) sum == want);
  close(sv[1]);
  return 0;
}

static int check_names(void)
{
  struct addrinfo hints, *res = 0, *p;
  memset(&hints, 0, sizeof hints);
  hints.ai_family = AF_INET;
  hints.ai_socktype = SOCK_STREAM;
  CHECK(getaddrinfo("localhost", "80", &hints, &res) == 0 && res);
  CHECK(res->ai_family == AF_INET && res->ai_socktype == SOCK_STREAM && res->ai_addrlen == sizeof(struct sockaddr_in));
  struct sockaddr_in *in = (struct sockaddr_in *) res->ai_addr;
  CHECK(in->sin_family == AF_INET && in->sin_len == sizeof *in && in->sin_port == htons(80) && in->sin_addr.s_addr == htonl(INADDR_LOOPBACK));
  freeaddrinfo(res);
  /* No hints: the host decides the families and socket types. */
  res = 0;
  CHECK(getaddrinfo("localhost", 0, 0, &res) == 0 && res);
  int found = 0;
  for (p = res; p; p = p->ai_next)
    if (p->ai_family == AF_INET || p->ai_family == AF_INET6) found++;
  CHECK(found > 0);
  freeaddrinfo(res);
  /* Numeric host and canonical name. */
  memset(&hints, 0, sizeof hints);
  hints.ai_flags = AI_NUMERICHOST | AI_NUMERICSERV;
  hints.ai_family = AF_UNSPEC;
  hints.ai_socktype = SOCK_DGRAM;
  CHECK(getaddrinfo("::1", "5353", &hints, &res) == 0 && res);
  CHECK(res->ai_family == AF_INET6 && res->ai_addrlen == sizeof(struct sockaddr_in6));
  struct sockaddr_in6 *in6 = (struct sockaddr_in6 *) res->ai_addr;
  CHECK(in6->sin6_len == sizeof *in6 && in6->sin6_family == AF_INET6 && in6->sin6_port == htons(5353) && IN6_IS_ADDR_LOOPBACK(&in6->sin6_addr));
  freeaddrinfo(res);
  errno = 0;
  CHECK(getaddrinfo("999.1.1.1", 0, &hints, &res) == EAI_NONAME && EAI_NONAME == 8);
  const char *msg = gai_strerror(EAI_NONAME);
  CHECK(msg && strstr(msg, "not known"));
  CHECK(getaddrinfo(0, 0, 0, &res) == EAI_NONAME);
  /* getnameinfo, numeric. */
  struct sockaddr_in sa;
  memset(&sa, 0, sizeof sa);
  sa.sin_len = sizeof sa;
  sa.sin_family = AF_INET;
  sa.sin_port = htons(8080);
  sa.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  char host[64], serv[16];
  CHECK(getnameinfo((struct sockaddr *) &sa, sizeof sa, host, sizeof host, serv, sizeof serv, NI_NUMERICHOST | NI_NUMERICSERV) == 0);
  CHECK(!strcmp(host, "127.0.0.1") && !strcmp(serv, "8080"));
  /* gethostbyname */
  struct hostent *he = gethostbyname("localhost");
  CHECK(he && he->h_addrtype == AF_INET && he->h_length == 4 && he->h_addr_list[0]);
  CHECK(((unsigned char *) he->h_addr_list[0])[0] == 127);
  CHECK(gethostbyname("no-such-host.invalid") == 0);
  /* inet_* */
  unsigned char b6[16];
  char text[64];
  CHECK(inet_pton(AF_INET6, "::1", b6) == 1 && b6[15] == 1 && b6[0] == 0);
  CHECK(inet_ntop(AF_INET6, b6, text, sizeof text) && !strcmp(text, "::1"));
  CHECK(inet_pton(AF_INET6, "2001:db8:0:0:1::ff", b6) == 1);
  CHECK(inet_ntop(AF_INET6, b6, text, sizeof text) && !strcmp(text, "2001:db8::1:0:0:ff"));
  CHECK(inet_pton(AF_INET6, "::ffff:1.2.3.4", b6) == 1 && b6[10] == 0xff && b6[12] == 1 && b6[15] == 4);
  CHECK(inet_ntop(AF_INET6, b6, text, sizeof text) && !strcmp(text, "::ffff:1.2.3.4"));
  CHECK(inet_pton(AF_INET6, "1::2::3", b6) == 0 && inet_pton(AF_INET6, "12345::", b6) == 0 && inet_pton(AF_INET6, ":1", b6) == 0);
  CHECK(inet_ntop(AF_INET6, b6, text, 3) == 0 && errno == ENOSPC);
  struct in_addr ia;
  CHECK(inet_aton("10.1.2.3", &ia) == 1 && ia.s_addr == htonl(0x0a010203));
  CHECK(inet_aton("0x7f.1", &ia) == 1 && ia.s_addr == htonl(0x7f000001));
  CHECK(inet_aton("1.2.3.4.5", &ia) == 0 && inet_aton("a.b", &ia) == 0);
  CHECK(inet_addr("192.168.1.1") == htonl(0xc0a80101) && inet_addr("x") == (in_addr_t) -1);
  ia.s_addr = htonl(0x0a000001);
  CHECK(!strcmp(inet_ntoa(ia), "10.0.0.1"));
  return 0;
}

int main(void)
{
  struct sockaddr_in a4;
  struct sockaddr_in6 a6;
  int r;
  memset(&a4, 0, sizeof a4);
  a4.sin_len = sizeof a4;
  a4.sin_family = AF_INET;
  a4.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  if ((r = tcp_echo(AF_INET, &a4, sizeof a4))) return r;
  int s6 = socket(AF_INET6, SOCK_STREAM, 0);
  struct sockaddr_in6 probe;
  memset(&probe, 0, sizeof probe);
  probe.sin6_len = sizeof probe;
  probe.sin6_family = AF_INET6;
  probe.sin6_addr = in6addr_loopback;
  if (s6 >= 0 && bind(s6, (struct sockaddr *) &probe, sizeof probe) == 0) { /* IPv6 on the loopback */
    close(s6);
    a6 = probe;
    if ((r = tcp_echo(AF_INET6, &a6, sizeof a6))) return r;
  } else {
    puts("net: no IPv6 loopback, skipped");
  }
  if ((r = check_errors())) return r;
  if ((r = check_options())) return r;
  if ((r = check_udp())) return r;
  if ((r = check_unix())) return r;
  if ((r = check_poll())) return r;
  if ((r = check_nonblocking_connect())) return r;
  if ((r = check_msg())) return r;
  if ((r = check_bulk())) return r;
  if ((r = check_names())) return r;
  puts("net: ok");
  return 0;
}
