// getifaddrs and the if_* functions: the loopback interface in Darwin's layouts. The exit code is the number of the
// first check that fails.
#include <errno.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <net/if_dl.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <string.h>
#include <sys/socket.h>

static int n;
#define CHECK(c) do { n++; if (!(c)) return n; } while (0)

int main(void) {
  struct ifaddrs* list;
  char name[IF_NAMESIZE], lo[IF_NAMESIZE] = "";
  unsigned index = 0;
  int v4 = 0, link = 0;

  CHECK(getifaddrs(&list) == 0 && list);

  for (struct ifaddrs* i = list; i; i = i->ifa_next) {
    CHECK(i->ifa_name[0]);

    if (!(i->ifa_flags & IFF_LOOPBACK))
      continue;

    CHECK(i->ifa_addr);
    CHECK(i->ifa_flags & IFF_UP);

    if (i->ifa_addr->sa_family == AF_LINK) {
      struct sockaddr_dl* dl = (struct sockaddr_dl*)i->ifa_addr;
      CHECK(!link && !v4 && dl->sdl_len >= 20 && dl->sdl_type == 24 && dl->sdl_alen == 0);
      CHECK(dl->sdl_nlen == strlen(i->ifa_name) && !memcmp(dl->sdl_data, i->ifa_name, dl->sdl_nlen));
      CHECK(i->ifa_data && ((struct if_data*)i->ifa_data)->ifi_mtu >= 1280);
      index = dl->sdl_index;
      strcpy(lo, i->ifa_name);
      link = 1;
    } else if (i->ifa_addr->sa_family == AF_INET) {
      struct sockaddr_in* in = (struct sockaddr_in*)i->ifa_addr;
      struct sockaddr_in* mask = (struct sockaddr_in*)i->ifa_netmask;
      CHECK(in->sin_len == sizeof *in);
      CHECK(mask && mask->sin_family == AF_INET && ntohl(mask->sin_addr.s_addr) >= 0xff000000);
      CHECK(i->ifa_dstaddr != NULL);
      v4 |= (ntohl(in->sin_addr.s_addr) >> 24) == 127; /* a host may have more addresses */
    } else if (i->ifa_addr->sa_family == AF_INET6) {
      CHECK(i->ifa_addr->sa_len == sizeof(struct sockaddr_in6) && i->ifa_netmask);
    }
  }

  freeifaddrs(list);
  CHECK(link && v4 && index);
  CHECK(if_nametoindex(lo) == index);
  CHECK(if_indextoname(index, name) == name && !strcmp(name, lo));
  errno = 0;
  CHECK(if_nametoindex("nope0") == 0 && errno == ENXIO);
  errno = 0;
  CHECK(if_indextoname(9999, name) == NULL && errno == ENXIO);

  struct if_nameindex* all = if_nameindex();
  int found = 0;
  CHECK(all != NULL);
  for (int i = 0; all[i].if_index; i++)
    found += all[i].if_index == index && !strcmp(all[i].if_name, lo);
  if_freenameindex(all);
  CHECK(found == 1);
  return 0;
}
