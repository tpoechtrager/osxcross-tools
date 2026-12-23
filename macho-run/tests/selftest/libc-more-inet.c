// inet_network, inet_netof, inet_lnaof, inet_makeaddr, inet_net_pton, inet_net_ntop and the IPv6 option and routing
// header calls (inet6_opt_*, inet6_rth_*, inet6_option_*). The exit code is the number of the first check that fails.
#define __APPLE_USE_RFC_3542 1
#include <arpa/inet.h>
#include <netinet/in.h>
#if __has_include(<netinet/ip6.h>) // not in the iPhoneOS 4.2 SDK
#include <netinet/ip6.h>
#endif
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>

static int n;
#define CHECK(c) do { n++; if (!(c)) { fprintf(stderr, "check %d failed\n", n); return n; } } while (0)

int main(void) {
  struct in_addr in;
  unsigned char bytes[16];
  char text[64];

  CHECK(inet_network("127") == 0x7f && inet_network("192.168.1.2") == 0xc0a80102);
  CHECK(inet_network("0x10.010") == 0x1008 && inet_network("bad") == INADDR_NONE);
  in.s_addr = htonl(0x0a010203);
  CHECK(inet_netof(in) == 10 && inet_lnaof(in) == 0x010203);
  CHECK(inet_makeaddr(10, 0x010203).s_addr == in.s_addr);
  memset(bytes, 0, sizeof bytes);
  CHECK(inet_net_pton(AF_INET, "10.1/16", bytes, sizeof bytes) == 16 && bytes[0] == 10 && bytes[1] == 1);
  CHECK(inet_net_ntop(AF_INET, bytes, 16, text, sizeof text) && !strcmp(text, "10.1/16"));
  CHECK(inet_net_pton(AF_INET6, "2001:db8::/48", bytes, sizeof bytes) == 48 && bytes[0] == 0x20 && bytes[3] == 0xb8);
  CHECK(inet_net_ntop(AF_INET6, bytes, 48, text, sizeof text) && !strcmp(text, "2001:db8::/48"));
  CHECK(inet_net_pton(AF_INET, "x", bytes, sizeof bytes) == -1);

#if __has_include(<netinet/ip6.h>)
  {
    union {
      struct cmsghdr h;
      unsigned char space[256];
    } buf;
    unsigned char value[4] = {1, 2, 3, 4}, got[4], type;
    void* data;
    socklen_t length;
    int size, offset;

    size = inet6_opt_init(0, 0);
    CHECK(size == 2);
    size = inet6_opt_append(0, 0, size, 0x1e, 4, 4, 0);
    size = inet6_opt_finish(0, 0, size);
    CHECK(size == 16 || size == 8);
    CHECK(inet6_opt_init(buf.space, size) == 2);
    offset = inet6_opt_append(buf.space, size, 2, 0x1e, 4, 4, &data);
    CHECK(offset > 2 && data);
    CHECK(inet6_opt_set_val(data, 0, value, 4) == 4);
    CHECK(inet6_opt_finish(buf.space, size, offset) == size);
    CHECK(inet6_opt_next(buf.space, size, 0, &type, &length, &data) > 0 && type == 0x1e && length == 4);
    CHECK(inet6_opt_get_val(data, 0, got, 4) == 4 && !memcmp(got, value, 4));
    CHECK(inet6_opt_find(buf.space, size, 0, 0x1e, &length, &data) > 0 && length == 4);
    CHECK(inet6_opt_find(buf.space, size, 0, 0x2e, &length, &data) == -1);
  }

  {
    unsigned char in_header[128], out_header[128];
    struct in6_addr a, b;

    CHECK(inet_pton(AF_INET6, "2001:db8::1", &a) == 1 && inet_pton(AF_INET6, "2001:db8::2", &b) == 1);
    CHECK(inet6_rth_space(IPV6_RTHDR_TYPE_0, 2) == 40);
    CHECK(inet6_rth_init(in_header, sizeof in_header, IPV6_RTHDR_TYPE_0, 2) == in_header);
    CHECK(inet6_rth_add(in_header, &a) == 0 && inet6_rth_add(in_header, &b) == 0);
    CHECK(inet6_rth_add(in_header, &b) == -1);
    CHECK(inet6_rth_segments(in_header) == 2);
    CHECK(!memcmp(inet6_rth_getaddr(in_header, 1), &b, sizeof b) && !inet6_rth_getaddr(in_header, 2));
    CHECK(inet6_rth_reverse(in_header, out_header) == 0);
    CHECK(!memcmp(inet6_rth_getaddr(out_header, 0), &b, sizeof b));
  }

  {
    union {
      struct cmsghdr h;
      unsigned char space[256];
    } buf;
    struct cmsghdr* c = 0;
    unsigned char option[6] = {0x1e, 4, 9, 8, 7, 6}, *found = 0;

    CHECK(inet6_option_space(6) > 6);
    CHECK(inet6_option_init(buf.space, &c, 22 /* IPV6_2292HOPOPTS */) == 0 && c == &buf.h);
    CHECK(inet6_option_append(c, option, 4, 2) == 0);
    CHECK(inet6_option_find(c, &found, 0x1e) == 0 && found && !memcmp(found, option, 6));
  }
#endif
  return 0;
}
