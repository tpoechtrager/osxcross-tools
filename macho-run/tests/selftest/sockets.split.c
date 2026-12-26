/* Sockets: TCP, Unix sockets, their options, errors and the end of a connection, and names. */
//--- sock-reset.c
/* Writes to a TCP socket without a peer: never connected (ENOTCONN), refused, reset by the peer or shut down
   (EPIPE). The output is that of macOS 26. */
#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/uio.h>
#include <unistd.h>
static void snd(const char* w, int fd) { for (int i = 0; i < 2; i++) { errno = 0; ssize_t r = send(fd, "x", 1, 0); printf("%s send %zd %d\n", w, r, r < 0 ? errno : 0); struct iovec v = {"y", 1}; struct msghdr m = {0}; m.msg_iov = &v; m.msg_iovlen = 1; errno = 0; r = sendmsg(fd, &m, 0); printf("%s sendmsg %zd %d\n", w, r, r < 0 ? errno : 0); errno=0; r = write(fd, "z", 1); printf("%s write %zd %d\n", w, r, r<0?errno:0); } }
/* Waits until data or the reset of the peer has arrived. */
static void hangup(int fd) {
  struct pollfd p = {fd, POLLIN, 0};
  poll(&p, 1, 5000);
}
static void addr(struct sockaddr_in* s) { memset(s, 0, sizeof *s); s->sin_family = AF_INET; s->sin_addr.s_addr = htonl(INADDR_LOOPBACK); }
static int lst(struct sockaddr_in* s) { int l = socket(AF_INET, SOCK_STREAM, 0); socklen_t n = sizeof *s; addr(s); bind(l, (void*)s, sizeof *s); listen(l, 1); getsockname(l, (void*)s, &n); return l; }
int main(void) {
  signal(SIGPIPE, SIG_IGN);
  struct sockaddr_in s; int l = lst(&s), c, a;
  c = socket(AF_INET, SOCK_STREAM, 0); snd("never", c); close(c);
  close(l); c = socket(AF_INET, SOCK_STREAM, 0); errno = 0; printf("connect %d\n", connect(c, (void*)&s, sizeof s)); snd("refused", c); close(c);
  l = lst(&s); c = socket(AF_INET, SOCK_STREAM, 0); connect(c, (void*)&s, sizeof s); a = accept(l, 0, 0); write(c, "q", 1); hangup(a); close(a); hangup(c); snd("reset client", c); close(c);
  c = socket(AF_INET, SOCK_STREAM, 0); connect(c, (void*)&s, sizeof s); a = accept(l, 0, 0); write(a, "q", 1); hangup(c); close(c); hangup(a); snd("reset accepted", a); close(a);
  c = socket(AF_INET, SOCK_STREAM, 0); connect(c, (void*)&s, sizeof s); a = accept(l, 0, 0); shutdown(c, SHUT_WR); snd("after own shutdown", c);
  c = socket(AF_INET, SOCK_STREAM, 0); snd("never shut", (shutdown(c, SHUT_WR), c));
  return 0;
}
//--- sock-reset.expected
never send -1 57
never sendmsg -1 57
never write -1 57
never send -1 57
never sendmsg -1 57
never write -1 57
connect -1
refused send -1 32
refused sendmsg -1 32
refused write -1 32
refused send -1 32
refused sendmsg -1 32
refused write -1 32
reset client send -1 32
reset client sendmsg -1 32
reset client write -1 32
reset client send -1 32
reset client sendmsg -1 32
reset client write -1 32
reset accepted send -1 32
reset accepted sendmsg -1 32
reset accepted write -1 32
reset accepted send -1 32
reset accepted sendmsg -1 32
reset accepted write -1 32
after own shutdown send -1 32
after own shutdown sendmsg -1 32
after own shutdown write -1 32
after own shutdown send -1 32
after own shutdown sendmsg -1 32
after own shutdown write -1 32
never shut send -1 57
never shut sendmsg -1 57
never shut write -1 57
never shut send -1 57
never shut sendmsg -1 57
never shut write -1 57
//--- sockatmark.c
/* sockatmark() on a TCP connection with out of band data. The output is that of macOS 26. */
#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <stdio.h>
#include <string.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>

int main(void) {
  struct sockaddr_in s;
  socklen_t n = sizeof s;
  char c[8];
  memset(&s, 0, sizeof s);
  s.sin_family = AF_INET;
  s.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  int l = socket(AF_INET, SOCK_STREAM, 0);
  bind(l, (void*)&s, sizeof s);
  listen(l, 1);
  getsockname(l, (void*)&s, &n);
  int a = socket(AF_INET, SOCK_STREAM, 0);
  connect(a, (void*)&s, sizeof s);
  int b = accept(l, 0, 0);
  printf("nothing: %d\n", sockatmark(b));
  send(a, "ab", 2, 0);
  send(a, "!", 1, MSG_OOB);
  /* Wait for the out of band byte itself: the data before it can arrive first. */
  fd_set urgent;
  FD_ZERO(&urgent);
  FD_SET(b, &urgent);
  struct timeval limit = {5, 0};
  select(b + 1, 0, 0, &urgent, &limit);
  printf("before the mark: %d\n", sockatmark(b));
  printf("read: %d\n", (int)recv(b, c, sizeof c, 0));
  printf("at the mark: %d\n", sockatmark(b));
  printf("oob: %d %c\n", (int)recv(b, c, 1, MSG_OOB), c[0]);
  int r = sockatmark(-1);
  printf("bad descriptor: %d %d\n", r, errno);
  return 0;
}
//--- sockatmark.expected
nothing: 0
before the mark: 0
read: 2
at the mark: 1
oob: 1 !
bad descriptor: -1 9
//--- peer-closed.c
/* What a program sees when the other end is closed (poll on a pipe, read on a pty), the credentials of the peer of a local
   socket, and the errors of a rwlock. The .expected file is the output on macOS 27. */
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/ucred.h>
#include <sys/un.h>
#include <unistd.h>

#ifndef SOL_LOCAL /* of <sys/un.h>, not in old SDKs */
#define SOL_LOCAL 0
#endif
#ifndef LOCAL_PEERPID
#define LOCAL_PEERPID 2
#endif

int main(void) {
  int p[2], master, slave;
  char buf[8];
  struct pollfd pfd;
  struct xucred cred;
  pid_t pid = 0;
  socklen_t len;
  pthread_rwlock_t lock = PTHREAD_RWLOCK_INITIALIZER;

  pipe(p);
  close(p[1]);
  pfd = (struct pollfd){p[0], POLLIN, 0};
  printf("poll %d", poll(&pfd, 1, 1000));
  printf(" %#x\n", pfd.revents);

  master = posix_openpt(O_RDWR | O_NOCTTY);
  if (master < 0 || grantpt(master) || unlockpt(master) || (slave = open(ptsname(master), O_RDWR | O_NOCTTY)) < 0) {
    printf("no pty\n");
    return 1;
  }
  close(slave);
  printf("read %d\n", (int)read(master, buf, sizeof buf));

  socketpair(AF_UNIX, SOCK_STREAM, 0, p);
  len = sizeof cred;
  printf("LOCAL_PEERCRED %d", getsockopt(p[0], SOL_LOCAL, LOCAL_PEERCRED, &cred, &len));
  printf(" %d %d %d\n", (int)len, cred.cr_uid == geteuid(), cred.cr_groups[0] == getegid());
  len = sizeof pid;
  printf("LOCAL_PEERPID %d", getsockopt(p[0], SOL_LOCAL, LOCAL_PEERPID, &pid, &len));
  printf(" %d %d\n", (int)len, pid == getpid());

  pthread_rwlock_wrlock(&lock);
  printf("rdlock %d\n", pthread_rwlock_rdlock(&lock) == EDEADLK);
  printf("wrlock %d\n", pthread_rwlock_wrlock(&lock) == EDEADLK);
  printf("destroy %d\n", pthread_rwlock_destroy(&lock) == EBUSY);
  pthread_rwlock_unlock(&lock);
  printf("destroy %d\n", pthread_rwlock_destroy(&lock));
  return 0;
}
//--- peer-closed.expected
poll 1 0x11
read 0
LOCAL_PEERCRED 0 76 1 1
LOCAL_PEERPID 0 4 1
rdlock 1
wrlock 1
destroy 1
destroy 0
//--- private-socket.c
/* The address of a Unix socket below /private/tmp, which is /tmp. The .expected file is the output on macOS 27. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

int main(void) {
  char dir[] = "/tmp/private-socket.XXXXXX";
  struct sockaddr_un a = {.sun_family = AF_UNIX};
  int s = socket(AF_UNIX, SOCK_STREAM, 0), c = socket(AF_UNIX, SOCK_STREAM, 0);

  if (!mkdtemp(dir))
    return 1;
  snprintf(a.sun_path, sizeof a.sun_path, "/private%s/s", dir);
  printf("bind %d\n", bind(s, (struct sockaddr*)&a, sizeof a));
  printf("listen %d\n", listen(s, 1));
  printf("connect %d\n", connect(c, (struct sockaddr*)&a, sizeof a));
  printf("in /tmp: %d\n", access(a.sun_path + strlen("/private"), F_OK));
  unlink(a.sun_path);
  rmdir(dir);
  return 0;
}
//--- private-socket.expected
bind 0
listen 0
connect 0
in /tmp: 0
//--- unix-shutdown.c
// shutdown of the two ends of a socketpair: after the peer has shut its write side, the other end can still shut its
// own (libevent's main/combined). After the peer has closed, shutdown fails with ENOTCONN. The exit code is the
// number of the first check that fails.
#include <errno.h>
#include <sys/socket.h>
#include <unistd.h>

static int n;
#define CHECK(c) do { n++; if (!(c)) return n; } while (0)

int main(void) {
  int s[2];
  char c;

  CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, s) == 0);
  CHECK(shutdown(s[0], SHUT_WR) == 0 && read(s[1], &c, 1) == 0);
  CHECK(shutdown(s[1], SHUT_WR) == 0 && read(s[0], &c, 1) == 0);
  close(s[0]);
  close(s[1]);
  CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, s) == 0 && close(s[1]) == 0);
  CHECK(shutdown(s[0], SHUT_WR) == -1 && errno == ENOTCONN);
  return 0;
}
//--- unix-reset.c
// A Unix stream socket whose peer closed with unread data: the end of the stream and EPIPE, as on macOS 26 (Linux
// reports ECONNRESET). The exit code is the number of the first check that fails.
#include <errno.h>
#include <signal.h>
#include <sys/socket.h>
#include <sys/uio.h>
#include <unistd.h>

static int n;
#define CHECK(c) do { n++; if (!(c)) return n; } while (0)

// A socket pair whose second end wrote WROTE bytes, got 3 and closed without reading them.
static int closed_peer(int wrote) {
  int s[2];
  if (socketpair(AF_UNIX, SOCK_STREAM, 0, s) || (wrote && write(s[1], "x", 1) != 1) || write(s[0], "foo", 3) != 3 ||
      close(s[1]))
    return -1;
  return s[0];
}

int main(void) {
  char b[8];
  struct iovec v = {b, sizeof b};
  struct msghdr m = {0};
  int fd;

  signal(SIGPIPE, SIG_IGN);
  m.msg_iov = &v;
  m.msg_iovlen = 1;
  CHECK((fd = closed_peer(0)) >= 0);
  CHECK(read(fd, b, sizeof b) == 0 && read(fd, b, sizeof b) == 0);
  CHECK(write(fd, "a", 1) == -1 && errno == EPIPE);
  CHECK((fd = closed_peer(0)) >= 0);
  CHECK(recv(fd, b, sizeof b, 0) == 0);
  CHECK((fd = closed_peer(0)) >= 0);
  CHECK(recvmsg(fd, &m, 0) == 0 && m.msg_flags == 0);
  CHECK((fd = closed_peer(1)) >= 0);
  CHECK(read(fd, b, sizeof b) == 1 && read(fd, b, sizeof b) == 0);
  CHECK((fd = closed_peer(0)) >= 0);
  CHECK(send(fd, "a", 1, 0) == -1 && errno == EPIPE);
  CHECK((fd = closed_peer(0)) >= 0);
  CHECK(write(fd, "a", 1) == -1 && errno == EPIPE);

  // A socket as standard descriptor works in both directions.
  int sv[2];
  CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, sv) == 0 && dup2(sv[1], 0) == 0 && dup2(sv[1], 2) == 2);
  CHECK(write(0, "in", 2) == 2 && read(sv[0], b, sizeof b) == 2);
  CHECK(write(sv[0], "er", 2) == 2 && read(2, b, sizeof b) == 2);
  return 0;
}
//--- udp-options.c
// Source-specific multicast and socket options on Unix sockets, with the results of macOS 26. The exit code is the
// number of the first check that fails.
#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <string.h>
#include <sys/socket.h>

static int n;
#define CHECK(c) do { n++; if (!(c)) return n; } while (0)

int main(void) {
  int s = socket(AF_INET, SOCK_DGRAM, 0), one = 1;
  struct sockaddr_in a = {.sin_len = sizeof a, .sin_family = AF_INET};
  struct ip_mreq_source m = {0};
  m.imr_multiaddr.s_addr = inet_addr("239.255.0.1");
  m.imr_sourceaddr.s_addr = inet_addr("10.0.0.1");

  CHECK(s >= 0 && bind(s, (void*)&a, sizeof a) == 0);

  if (setsockopt(s, IPPROTO_IP, IP_ADD_SOURCE_MEMBERSHIP, &m, sizeof m) != 0) {
    CHECK(errno == ENODEV || errno == EADDRNOTAVAIL || errno == ENETUNREACH); // a host without multicast
    return 0;
  }

  CHECK(setsockopt(s, IPPROTO_IP, IP_ADD_SOURCE_MEMBERSHIP, &m, sizeof m) == -1 && errno == EADDRNOTAVAIL);
  CHECK(setsockopt(s, IPPROTO_IP, IP_DROP_SOURCE_MEMBERSHIP, &m, sizeof m) == 0);
  CHECK(setsockopt(s, IPPROTO_IP, IP_DROP_SOURCE_MEMBERSHIP, &m, sizeof m) == -1);

  for (int type = SOCK_STREAM; type <= SOCK_DGRAM; type++) {
    int u = socket(AF_UNIX, type, 0);
    CHECK(u >= 0);
    CHECK(setsockopt(u, SOL_SOCKET, SO_REUSEPORT, &one, sizeof one) == 0);
    CHECK(setsockopt(u, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one) == 0);
  }

  return 0;
}
//--- gai-numeric.c
// getaddrinfo of a numeric address with a hint of the other address family, as on macOS 26: an IPv4 address is
// mapped for AF_INET6, an IPv6 address is EAI_NONAME for AF_INET. The exit code is the number of the first check
// that fails.
#include <netdb.h>
#include <netinet/in.h>
#include <string.h>

static int resolve(const char* host, int family) {
  struct addrinfo hints, *res = 0;
  memset(&hints, 0, sizeof hints);
  hints.ai_family = family;
  hints.ai_socktype = SOCK_STREAM;
  int rc = getaddrinfo(host, "80", &hints, &res);
  if (res)
    freeaddrinfo(res);
  return rc;
}

int main(void) {
  struct addrinfo hints, *res = 0;
  memset(&hints, 0, sizeof hints);
  hints.ai_family = AF_INET6;
  hints.ai_socktype = SOCK_STREAM;
  if (resolve("127.0.0.1", AF_INET) != 0)
    return 1;
  if (resolve("::1", AF_INET) != EAI_NONAME)
    return 2;
  if (getaddrinfo("127.0.0.1", "80", &hints, &res) != 0 || res->ai_family != AF_INET6)
    return 3;
  if (!IN6_IS_ADDR_V4MAPPED(&((struct sockaddr_in6*)res->ai_addr)->sin6_addr))
    return 4;
  freeaddrinfo(res);
  return 0;
}
//--- netdb-services.c
// getservbyname, getservbyport, getprotobyname and getprotobynumber (from /etc/services and /etc/protocols of the
// host) and issetugid. The exit code is the number of the first check that fails.
#include <netdb.h>
#include <netinet/in.h>
#include <string.h>
#include <unistd.h>

static int n;
#define CHECK(c) do { n++; if (!(c)) return n; } while (0)

int main(void) {
  struct servent* s;
  struct protoent* p;

  s = getservbyname("http", "tcp");
  CHECK(s && s->s_port == htons(80) && !strcmp(s->s_name, "http") && !strcmp(s->s_proto, "tcp"));
  s = getservbyport(htons(443), "tcp");
  CHECK(s && !strcmp(s->s_name, "https"));
  CHECK(getservbyname("no-such-service", 0) == 0);
  p = getprotobynumber(IPPROTO_TCP);
  CHECK(p && !strcmp(p->p_name, "tcp"));
  p = getprotobyname("udp");
  CHECK(p && p->p_proto == IPPROTO_UDP);
  CHECK(getprotobynumber(250) == 0);
  CHECK(issetugid() == 0);
  return 0;
}
//--- connectx.c
// connectx on a TCP socket over the loopback: with and without a source address and data, and its errors. The exit
// code is the number of the first check that fails.
#include <errno.h>
#include <netinet/in.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/uio.h>
#include <unistd.h>

static int n;
#define CHECK(c) do { n++; if (!(c)) return n; } while (0)

int main(void) {
  struct sockaddr_in addr, source, peer;
  socklen_t len = sizeof addr;
  memset(&addr, 0, sizeof addr);
  addr.sin_len = sizeof addr;
  addr.sin_family = AF_INET;
  addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  source = addr;
  int l = socket(AF_INET, SOCK_STREAM, 0);
  CHECK(l >= 0 && bind(l, (void*)&addr, len) == 0 && listen(l, 4) == 0 && getsockname(l, (void*)&addr, &len) == 0);

  sa_endpoints_t ends;
  memset(&ends, 0, sizeof ends);
  ends.sae_dstaddr = (void*)&addr;
  ends.sae_dstaddrlen = sizeof addr;
  int s = socket(AF_INET, SOCK_STREAM, 0), c;
  char data[16];
  CHECK(connectx(s, &ends, SAE_ASSOCID_ANY, 0, 0, 0, 0, 0) == 0);
  c = accept(l, 0, 0);
  CHECK(c >= 0 && write(s, "one", 3) == 3 && read(c, data, sizeof data) == 3 && !memcmp(data, "one", 3));
  errno = 0;
  CHECK(connectx(s, &ends, SAE_ASSOCID_ANY, 0, 0, 0, 0, 0) == -1 && errno == EISCONN);
  close(s);
  close(c);

  // A source address, data that goes with the connection, and the connection id.
  struct iovec iov[2] = {{"hel", 3}, {"lo", 2}};
  size_t sent = 0;
  sae_connid_t id = 0;
  ends.sae_srcaddr = (void*)&source;
  ends.sae_srcaddrlen = sizeof source;
  s = socket(AF_INET, SOCK_STREAM, 0);
  CHECK(connectx(s, &ends, SAE_ASSOCID_ANY, CONNECT_DATA_IDEMPOTENT, iov, 2, &sent, &id) == 0 && sent == 5 && id != 0);
  len = sizeof peer;
  c = accept(l, (void*)&peer, &len);
  CHECK(c >= 0 && peer.sin_addr.s_addr == source.sin_addr.s_addr);
  CHECK(recv(c, data, 5, MSG_WAITALL) == 5 && !memcmp(data, "hello", 5));
  close(s);
  close(c);

  s = socket(AF_INET, SOCK_STREAM, 0);
  errno = 0;
  CHECK(connectx(s, 0, SAE_ASSOCID_ANY, 0, 0, 0, 0, 0) == -1 && errno == EINVAL);
  memset(&ends, 0, sizeof ends);
  errno = 0;
  CHECK(connectx(s, &ends, SAE_ASSOCID_ANY, 0, 0, 0, 0, 0) == -1 && errno == EINVAL);
  close(s);
  close(l);
  errno = 0;
  ends.sae_dstaddr = (void*)&addr;
  ends.sae_dstaddrlen = sizeof addr;
  s = socket(AF_INET, SOCK_STREAM, 0);
  CHECK(connectx(s, &ends, SAE_ASSOCID_ANY, 0, 0, 0, 0, 0) == -1 && errno == ECONNREFUSED);
  return 0;
}
