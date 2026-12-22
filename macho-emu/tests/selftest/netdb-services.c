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
