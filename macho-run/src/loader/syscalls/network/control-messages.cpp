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

// The control messages of sendmsg and recvmsg: SCM_RIGHTS and the packet
// information.
// IPV6_RECVPKTINFO and IPV6_PKTINFO with struct in6_pktinfo on a macOS host.
#define __APPLE_USE_RFC_3542
#include "core/machine.h"
#include "guest/darwin-errors.h"
#include "syscalls/network/network-call.h"
#include "syscalls/syscalls.h"
#include <cstring>
#include <vector>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

namespace {

// The packet information of a datagram (the address and interface to send from,
// or those it arrived at). struct in_pktinfo and in6_pktinfo are the same on
// Darwin and the host; the types are not.
struct PktInfo {
  int level, type, hostType;
  size_t size;
};

const PktInfo PktInfos[] = {
#ifdef IP_PKTINFO
    {IPPROTO_IP, 26, IP_PKTINFO, 12},
#endif
#ifdef IPV6_PKTINFO
    {IPPROTO_IPV6, 46, IPV6_PKTINFO, 20},
#endif
};

struct HostCmsg {
  int level, type;
  std::vector<uint8_t> data;
};

} // namespace

// The descriptors in the SCM_RIGHTS messages of 'hm'.
std::vector<int> receivedDescriptors(msghdr &hm) {
  std::vector<int> received;

  for (cmsghdr *c = hm.msg_controllen ? CMSG_FIRSTHDR(&hm) : nullptr; c;
       c = CMSG_NXTHDR(&hm, c)) {
    if (c->cmsg_level == SOL_SOCKET && c->cmsg_type == SCM_RIGHTS) {
      const size_t at = received.size(), size = c->cmsg_len - CMSG_LEN(0);
      received.resize(at + size / sizeof(int));
      memcpy(received.data() + at, CMSG_DATA(c), size);
    }
  }

  return received;
}

// Converts the control messages of 'hm' into 'gc', at most 'controllen' bytes.
// A descriptor that does not fit is left in 'dropped' and MSG_CTRUNC is set in
// 'outFlags'.
void receivedControl(msghdr &hm, uint32_t controllen, std::vector<uint8_t> &gc,
                     std::vector<int> &kept, std::vector<int> &dropped,
                     int &outFlags) {
  for (cmsghdr *c = hm.msg_controllen ? CMSG_FIRSTHDR(&hm) : nullptr; c;
       c = CMSG_NXTHDR(&hm, c)) {
    const PktInfo *info = nullptr;

    for (const PktInfo &k : PktInfos)
      if (c->cmsg_level == k.level && c->cmsg_type == k.hostType)
        info = &k;

    if (info) {
      size_t at = gc.size();

      if (controllen < at + CMSG_HEADER + info->size) {
        outFlags |= 0x20;
        continue;
      }

      gc.resize(at + CMSG_HEADER + info->size, 0);
      put32(&gc[at], (uint32_t)(CMSG_HEADER + info->size));
      put32(&gc[at + 4], (uint32_t)info->level);
      put32(&gc[at + 8], (uint32_t)info->type);
      memcpy(&gc[at + CMSG_HEADER], CMSG_DATA(c), info->size);
      continue;
    }

    if (c->cmsg_level != SOL_SOCKET || c->cmsg_type != SCM_RIGHTS) {
      outFlags |= 0x20;
      continue;
    }

    size_t count = (c->cmsg_len - CMSG_LEN(0)) / sizeof(int);
    const uint8_t *d = CMSG_DATA(c);
    size_t room = controllen > gc.size() + CMSG_HEADER
                      ? (controllen - gc.size() - CMSG_HEADER) / 4
                      : 0;
    size_t keep = count < room ? count : room;

    for (size_t i = 0; i < count; i++) {
      int nf;
      memcpy(&nf, d + i * sizeof(int), sizeof nf);

      (i < keep ? kept : dropped).push_back(nf);
    }

    if (keep < count)
      outFlags |= 0x20;

    if (keep == 0)
      continue;

    size_t at2 = gc.size();
    gc.resize(at2 + ((CMSG_HEADER + keep * 4 + 3) & ~3u), 0);
    put32(&gc[at2], (uint32_t)(CMSG_HEADER + keep * 4));
    put32(&gc[at2 + 4], DARWIN_SOL_SOCKET);
    put32(&gc[at2 + 8], DARWIN_SCM_RIGHTS);

    for (size_t i = 0; i < keep; i++)
      memcpy(&gc[at2 + CMSG_HEADER + i * 4], d + i * sizeof(int), 4);
  }
}

// The control messages that the program sends, SCM_RIGHTS and the packet
// information, as those of the host.
int64_t NetCall::sentControl(uint64_t control, uint32_t controllen,
                             std::vector<uint8_t> &cbuf) {
  std::vector<uint8_t> g(controllen > 65536 ? 65536 : controllen);

  if (!mem.read(control, g.data(), g.size()))
    return -darwin::BAD_ADDRESS;

  size_t off = 0;
  std::vector<HostCmsg> messages;

  while (off + CMSG_HEADER <= g.size()) {
    uint32_t clen = get32(&g[off]);
    int level = (int)get32(&g[off + 4]);
    int type = (int)get32(&g[off + 8]);

    if (clen < CMSG_HEADER || off + clen > g.size())
      return -darwin::INVALID_ARGUMENT;

    HostCmsg m;

    if (level == DARWIN_SOL_SOCKET && type == DARWIN_SCM_RIGHTS) {
      for (size_t i = off + CMSG_HEADER; i + 4 <= off + clen; i += 4) {
        int f = (int)get32(&g[i]);

        if (!known(f))
          return -darwin::BAD_DESCRIPTOR;

        m.data.insert(m.data.end(), (uint8_t *)&f, (uint8_t *)&f + sizeof f);
      }

      m.level = SOL_SOCKET;
      m.type = SCM_RIGHTS;
    } else {
      const PktInfo *p = nullptr;

      for (const PktInfo &k : PktInfos)
        if (k.level == level && k.type == type && clen == CMSG_HEADER + k.size)
          p = &k;

      if (!p)
        return -darwin::INVALID_ARGUMENT;

      m.level = p->level;
      m.type = p->hostType;
      m.data.assign(&g[off + CMSG_HEADER], &g[off + CMSG_HEADER] + p->size);
    }

    messages.push_back(m);
    off += (clen + 3) & ~3u;
  }

  size_t space = 0;

  for (auto &m : messages)
    space += CMSG_SPACE(m.data.size());

  cbuf.assign(space, 0);
  size_t pos = 0;

  for (auto &m : messages) {
    cmsghdr *c = (cmsghdr *)&cbuf[pos];
    c->cmsg_len = CMSG_LEN(m.data.size());
    c->cmsg_level = m.level;
    c->cmsg_type = m.type;

    if (!m.data.empty())
      memcpy(CMSG_DATA(c), m.data.data(), m.data.size());

    pos += CMSG_SPACE(m.data.size());
  }

  return 0;
}

void NetCall::takeDescriptors(const std::vector<int> &kept,
                              const std::vector<int> &dropped) {
  for (int nf : dropped)
    close(nf);

  for (int nf : kept) {
    descriptors.add(nf, false);
    struct stat st;

    if (fstat(nf, &st) == 0 && S_ISSOCK(st.st_mode))
      descriptors.markSocket(nf);
  }
}
