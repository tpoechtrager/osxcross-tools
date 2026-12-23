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
