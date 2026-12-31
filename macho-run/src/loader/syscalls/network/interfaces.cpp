/***********************************************************************
 *  OSXCross tools                                                     *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-or-later                          *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  as published by the Free Software Foundation; either version 2     *
 *  or (at your option) any later version; see macho-run/COPYING.      *
 ***********************************************************************/

// The network interfaces of the host, for getifaddrs (interfaces.h).

#include "cpu/memory.h"
#include "support/own-descriptors.h"
#include "syscalls/network/interfaces.h"
#include "syscalls/network/errors.h"
#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <ifaddrs.h>
#include <net/if.h>
#include <netinet/in.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <unistd.h>
#include <vector>
#ifdef __linux__
#include <linux/if_link.h>
#include <linux/if_packet.h>
#endif

namespace {

// Keep in sync with macho-runtime/libc/net/interfaces.c. A socket address whose
// first byte (sa_len) is 0 is absent.
struct Record {
  char name[16];
  uint32_t flags, index;
  uint8_t addr[40]; // room for a link address with a long name
  uint8_t mask[28];
  uint8_t dst[28];
  uint8_t data[96]; // struct if_data, for link addresses
  uint32_t hasData, unused;
};

enum { DARWIN_INET = 2, DARWIN_LINK = 18, DARWIN_INET6 = 30 };

// struct sockaddr_in and sockaddr_in6 of Darwin from the host's (NULL and other
// families: absent).
void darwinAddress(const sockaddr *sa, int family, uint32_t index,
                   uint8_t *out) {
  if (!sa)
    return;

  if (family == AF_INET) { // the netmask of a host interface can have no family
    out[0] = 16;
    out[1] = DARWIN_INET;
    memcpy(out + 4, &reinterpret_cast<const sockaddr_in *>(sa)->sin_addr, 4);
  } else if (family == AF_INET6) {
    const sockaddr_in6 *in6 = reinterpret_cast<const sockaddr_in6 *>(sa);
    uint32_t scope = in6->sin6_scope_id;

    if (!scope && IN6_IS_ADDR_LINKLOCAL(&in6->sin6_addr))
      scope = index;

    out[0] = 28;
    out[1] = DARWIN_INET6;
    memcpy(out + 8, &in6->sin6_addr, 16);
    memcpy(out + 24, &scope, 4);
  }
}

uint32_t darwinFlags(uint32_t f) {
  // UP, BROADCAST, DEBUG, LOOPBACK, POINTOPOINT, RUNNING, NOARP, PROMISC,
  // ALLMULTI have Linux's values.
  uint32_t out =
      f & (IFF_UP | IFF_BROADCAST | IFF_DEBUG | IFF_LOOPBACK | IFF_POINTOPOINT |
           IFF_RUNNING | IFF_NOARP | IFF_PROMISC | IFF_ALLMULTI);
  return (f & IFF_MULTICAST) ? out | 0x8000 : out;
}

#ifdef __linux__
uint32_t mtuOf(const char *name) {
  LoaderFdLimit raised;
  int s = socket(AF_INET, SOCK_DGRAM, 0);
  uint32_t mtu = 0;

  if (s >= 0) {
    ifreq req = {};
    snprintf(req.ifr_name, sizeof req.ifr_name, "%s", name);

    if (ioctl(s, SIOCGIFMTU, &req) == 0)
      mtu = (uint32_t)req.ifr_mtu;

    close(s);
  }

  return mtu;
}

// The link address (sockaddr_dl) and if_data of an AF_PACKET entry.
void linkEntry(const ifaddrs *i, Record &r) {
  const sockaddr_ll *ll = reinterpret_cast<const sockaddr_ll *>(i->ifa_addr);
  bool loop = i->ifa_flags & IFF_LOOPBACK;
  // IFT_LOOP, IFT_ETHER, IFT_OTHER
  uint8_t type = loop ? 24 : ll->sll_hatype == 1 /* ARPHRD_ETHER */ ? 6 : 1;
  size_t nlen = strlen(r.name),
         alen = loop ? 0 : std::min<size_t>(ll->sll_halen, 8);
  uint16_t index = (uint16_t)r.index;

  r.addr[0] = (uint8_t)std::max<size_t>(20, 8 + nlen + alen);
  r.addr[1] = DARWIN_LINK;
  memcpy(r.addr + 2, &index, 2);
  r.addr[4] = type;
  r.addr[5] = (uint8_t)nlen;
  r.addr[6] = (uint8_t)alen;
  memcpy(r.addr + 8, r.name, nlen);
  memcpy(r.addr + 8 + nlen, ll->sll_addr, alen);

  // struct if_data: type, typelen, physical, addrlen, hdrlen, then from offset
  // 8 the u32 fields mtu, metric, baudrate, ipackets, ierrors, opackets,
  // oerrors, collisions, ibytes, obytes, imcasts, omcasts, iqdrops.
  r.data[0] = type;
  r.data[3] = (uint8_t)alen;
  r.data[4] = type == 6 ? 14 : 0;
  uint32_t v[13] = {};
  v[0] = mtuOf(r.name);

  if (const rtnl_link_stats *s =
          static_cast<const rtnl_link_stats *>(i->ifa_data)) {
    uint32_t stats[] = {s->rx_packets, s->rx_errors,  s->tx_packets,
                        s->tx_errors,  s->collisions, s->rx_bytes,
                        s->tx_bytes,   s->multicast,  0,
                        s->rx_dropped};
    memcpy(v + 3, stats, sizeof stats);
  }

  memcpy(r.data + 8, v, sizeof v);
  r.hasData = 1;
}
#endif

} // namespace

int64_t hostInterfaces(Memory &mem, uint64_t buf, uint64_t size) {
  ifaddrs *list;
  LoaderFdLimit raised; // getifaddrs opens a netlink socket

  if (getifaddrs(&list) != 0)
    return -socketError(errno);

  std::vector<Record> records;

  for (ifaddrs *i = list; i; i = i->ifa_next) {
    int family = i->ifa_addr ? i->ifa_addr->sa_family : AF_UNSPEC;
    Record r = {};

    snprintf(r.name, sizeof r.name, "%s", i->ifa_name);
    r.flags = darwinFlags(i->ifa_flags);
    r.index = if_nametoindex(r.name);

    if (family == AF_INET || family == AF_INET6) {
      darwinAddress(i->ifa_addr, family, r.index, r.addr);
      darwinAddress(i->ifa_netmask, family, 0, r.mask);

      // As on macOS: the loopback's destination is its address; other
      // interfaces have one only for broadcast (IPv4) and point to point.
      if (i->ifa_flags & IFF_LOOPBACK) {
        darwinAddress(i->ifa_addr, family, r.index, r.dst);
      } else if ((i->ifa_flags & IFF_POINTOPOINT) ||
                 ((i->ifa_flags & IFF_BROADCAST) && family == AF_INET)) {
        darwinAddress(i->ifa_broadaddr, family, r.index, r.dst);
      }
#ifdef __linux__
    } else if (family == AF_PACKET) {
      linkEntry(i, r);
#else
    } else if (family == AF_LINK) {
      memcpy(r.addr, i->ifa_addr,
             std::min<size_t>(i->ifa_addr->sa_len, sizeof r.addr));

      if (i->ifa_data) {
        memcpy(r.data, i->ifa_data, sizeof r.data);
        r.hasData = 1;
      }
#endif
    } else {
      continue;
    }

    records.push_back(r);
  }

  freeifaddrs(list);

  // Darwin lists the addresses of one interface together, the link address
  // first.
  std::stable_sort(
      records.begin(), records.end(), [](const Record &a, const Record &b) {
        bool aLink = a.addr[1] == DARWIN_LINK, bLink = b.addr[1] == DARWIN_LINK;
        return a.index != b.index ? a.index < b.index : aLink && !bLink;
      });

  size_t need = records.size() * sizeof(Record);

  if (need && need <= size && !mem.store(buf, records.data(), need))
    return -socketError(EFAULT);

  return (int64_t)need;
}
