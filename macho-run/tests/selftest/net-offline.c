/* getaddrinfo of numeric addresses with AI_ADDRCONFIG, on a host that has only the loopback interface. The results are
   those of macOS 27, where the flag does not apply to numeric addresses. */
#include <netdb.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>

static void resolve(const char* address, int family, int flags) {
  struct addrinfo hints, *result = NULL;

  memset(&hints, 0, sizeof hints);
  hints.ai_family = family;
  hints.ai_flags = flags;
  hints.ai_socktype = SOCK_STREAM;
  int error = getaddrinfo(address, "80", &hints, &result);
  printf("%s, family %d, flags %#x: %d\n", address, family, flags, error);
  if (!error)
    freeaddrinfo(result);
}

int main(void) {
  resolve("127.0.0.1", AF_UNSPEC, AI_ADDRCONFIG);
  resolve("127.0.0.1", AF_INET, AI_ADDRCONFIG);
  resolve("127.0.0.1", AF_INET, AI_DEFAULT);
  resolve("192.0.2.1", AF_INET, AI_ADDRCONFIG);
  resolve("::1", AF_UNSPEC, AI_ADDRCONFIG);
  resolve("::1", AF_INET6, AI_ADDRCONFIG);
  resolve("2001:db8::1", AF_INET6, AI_ADDRCONFIG);
  return 0;
}
