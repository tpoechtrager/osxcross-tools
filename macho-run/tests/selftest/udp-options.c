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
