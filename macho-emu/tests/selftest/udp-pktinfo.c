// IP_PKTINFO and IPV6_RECVPKTINFO over the loopback: a received datagram says at which address it arrived, and a
// sent one takes its source address from the control message. The exit code is the number of the first check
// that fails.
#define __APPLE_USE_RFC_3542
#include <netinet/in.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/uio.h>
#include <unistd.h>

static int n;
#define CHECK(c) do { n++; if (!(c)) return n; } while (0)

static int run(int family) {
  struct sockaddr_storage addr, from;
  socklen_t len;
  memset(&addr, 0, sizeof addr);
  addr.ss_family = (sa_family_t)family;
  if (family == AF_INET) {
    struct sockaddr_in* a = (void*)&addr;
    a->sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    len = sizeof *a;
  } else {
    struct sockaddr_in6* a = (void*)&addr;
    a->sin6_addr = in6addr_loopback;
    len = sizeof *a;
  }
  addr.ss_len = (uint8_t)len;
  int level = family == AF_INET ? IPPROTO_IP : IPPROTO_IPV6;
  int enable = family == AF_INET ? IP_PKTINFO : IPV6_RECVPKTINFO;
  int type = family == AF_INET ? IP_PKTINFO : IPV6_PKTINFO;
  size_t size = family == AF_INET ? sizeof(struct in_pktinfo) : sizeof(struct in6_pktinfo);

  int r = socket(family, SOCK_DGRAM, 0), s = socket(family, SOCK_DGRAM, 0), on = 1, got = 0;
  CHECK(r >= 0 && s >= 0 && bind(r, (void*)&addr, len) == 0);
  CHECK(setsockopt(r, level, enable, &on, sizeof on) == 0);
  socklen_t optlen = sizeof got;
  CHECK(getsockopt(r, level, enable, &got, &optlen) == 0 && got);
  // macOS takes a source address only from a bound socket.
  CHECK(bind(s, (void*)&addr, len) == 0);
  CHECK(getsockname(r, (void*)&addr, &len) == 0);

  union {
    struct cmsghdr h;
    char space[128];
  } control;
  memset(&control, 0, sizeof control);
  struct iovec iov = {"ping", 4};
  struct msghdr m;
  memset(&m, 0, sizeof m);
  m.msg_name = &addr;
  m.msg_namelen = len;
  m.msg_iov = &iov;
  m.msg_iovlen = 1;
  m.msg_control = &control;
  m.msg_controllen = CMSG_SPACE(size);
  struct cmsghdr* c = CMSG_FIRSTHDR(&m);
  c->cmsg_level = level;
  c->cmsg_type = type;
  c->cmsg_len = CMSG_LEN(size);
  if (family == AF_INET)
    ((struct in_pktinfo*)CMSG_DATA(c))->ipi_spec_dst.s_addr = htonl(INADDR_LOOPBACK);
  else
    ((struct in6_pktinfo*)CMSG_DATA(c))->ipi6_addr = in6addr_loopback;
  CHECK(sendmsg(s, &m, 0) == 4);

  char data[16];
  struct iovec riov = {data, sizeof data};
  memset(&control, 0, sizeof control);
  m.msg_name = &from;
  m.msg_namelen = sizeof from;
  m.msg_iov = &riov;
  m.msg_controllen = sizeof control;
  CHECK(recvmsg(r, &m, 0) == 4 && !memcmp(data, "ping", 4) && !(m.msg_flags & MSG_CTRUNC));
  c = CMSG_FIRSTHDR(&m);
  CHECK(c && c->cmsg_level == level && c->cmsg_type == type && c->cmsg_len == CMSG_LEN(size));
  if (family == AF_INET) {
    struct in_pktinfo* p = (void*)CMSG_DATA(c);
    CHECK(p->ipi_ifindex != 0 && p->ipi_addr.s_addr == htonl(INADDR_LOOPBACK));
  } else {
    struct in6_pktinfo* p = (void*)CMSG_DATA(c);
    CHECK(p->ipi6_ifindex != 0 && !memcmp(&p->ipi6_addr, &in6addr_loopback, 16));
  }
  CHECK(!CMSG_NXTHDR(&m, c));
  close(r);
  close(s);
  return 0;
}

int main(void) {
  int rc = run(AF_INET);
  return rc ? rc : run(AF_INET6);
}
