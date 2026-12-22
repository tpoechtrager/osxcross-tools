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
