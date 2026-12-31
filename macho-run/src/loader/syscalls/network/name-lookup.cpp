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

// getaddrinfo and getnameinfo, run by the resolver of the host.
#include "core/host-wait.h"
#include "core/machine.h"
#include "core/scheduler.h"
#include "guest/darwin-errors.h"
#include "support/own-descriptors.h"
#include "support/own-files-thread.h"
#include "syscalls/network/network-call.h"
#include "syscalls/syscalls.h"
#include <cstring>
#include <string>
#include <vector>
#include <arpa/inet.h>
#include <netdb.h>
#include <netinet/in.h>

namespace {

const FlagBit AiFlags[] = {
    {0x1, AI_PASSIVE},        {0x2, AI_CANONNAME},    {0x4, AI_NUMERICHOST},
    {0x1000, AI_NUMERICSERV}, {0x400, AI_ADDRCONFIG},
#ifdef AI_V4MAPPED // not on OpenBSD, neither is AI_ALL
    {0x100, AI_ALL},          {0x800, AI_V4MAPPED},   {0x200, AI_V4MAPPED},
#endif
};

const FlagBit NiFlags[] = {
    {0x1, NI_NOFQDN},      {0x2, NI_NUMERICHOST}, {0x4, NI_NAMEREQD},
    {0x8, NI_NUMERICSERV}, {0x10, NI_DGRAM},
};

// getaddrinfo and getnameinfo error codes of Darwin.
int darwinGaiError(int e) {
  switch (e) {
  case 0:
    return 0;
  case EAI_AGAIN:
    return 2;
  case EAI_BADFLAGS:
    return 3;
  case EAI_FAIL:
    return 4;
  case EAI_FAMILY:
    return 5;
  case EAI_MEMORY:
    return 6;
#ifdef EAI_NODATA
  case EAI_NODATA:
    return 7;
#endif
  case EAI_NONAME:
    return 8;
  case EAI_SERVICE:
    return 9;
  case EAI_SOCKTYPE:
    return 10;
  case EAI_SYSTEM:
    return 11;
  case EAI_OVERFLOW:
    return 14;
#ifdef EAI_ADDRFAMILY
  case EAI_ADDRFAMILY:
    // glibc's answer for a numeric address of the other family; Darwin's is
    // EAI_NONAME
    return 8;
#endif
  }

  return 4;
}

// The list of the program for 'res', at most 'room' bytes: the number of
// entries and then each of them.
std::vector<uint8_t> addrInfoList(const addrinfo *res, uint64_t room,
                                  uint32_t &count) {
  std::vector<uint8_t> out(4, 0);
  count = 0;

  for (const addrinfo *r = res; r; r = r->ai_next) {
    std::vector<uint8_t> addr = toGuestAddr(r->ai_addr, r->ai_addrlen);
    int fam = darwinFamily(r->ai_family);

    if (addr.empty() || fam < 0)
      continue;

    std::string canon = r->ai_canonname ? r->ai_canonname : "";
    uint32_t nameLen = r->ai_canonname ? (uint32_t)canon.size() + 1 : 0;
    size_t add = 20 + ((addr.size() + 3) & ~3u) + ((nameLen + 3) & ~3u);

    if (out.size() + add > room)
      break;

    size_t at = out.size();
    out.resize(at + add, 0);
    put32(&out[at], (uint32_t)fam);
    put32(&out[at + 4], (uint32_t)r->ai_socktype);
    put32(&out[at + 8], (uint32_t)r->ai_protocol);
    put32(&out[at + 12], (uint32_t)addr.size());
    put32(&out[at + 16], nameLen);
    memcpy(&out[at + 20], addr.data(), addr.size());

    if (nameLen)
      memcpy(&out[at + 20 + ((addr.size() + 3) & ~3u)], canon.c_str(), nameLen);

    count++;
  }

  return out;
}

} // namespace

// Runs a call of the resolver of the host, which opens sockets and files,
// without the loader lock.
void NetCall::resolve(const std::function<void()> &call) {
  calls.beforeWait(); // the answer of a name server can take long

  if (!machine.cpu().threadsRun() && !CallWorkers::onWorker()) {
#ifdef __APPLE__
    // The library keeps its connection to mDNSResponder. On a low number, the
    // program could replace it with dup2, and the library would then take that
    // file for its connection, wait a minute for an answer and close it.
    LowFdsTaken high;
#endif
    call();
    return;
  }

  HostWait unlocked(machine);
  runWithOwnFiles(call);
}

// Reads the hints at 'addr' for the name 'node' (null: none). Returns 0, an EAI
// code of Darwin or -errno.
int64_t NetCall::readHints(uint64_t addr, const std::string *node,
                           addrinfo &hints) {
  uint32_t h[4];

  if (!mem.read(addr, h, 16))
    return -darwin::BAD_ADDRESS;

  memset(&hints, 0, sizeof hints);

  if (h[0] & ~0x1f07u)
    return 3; // EAI_BADFLAGS

  hints.ai_flags =
      mapBits(AiFlags, sizeof AiFlags / sizeof AiFlags[0], (int)h[0], true);
  int fam = hostFamily((int)h[1]);

  if (fam < 0)
    return 5; // EAI_FAMILY

  if (h[2] > 3)
    return 12; // EAI_BADHINTS: Darwin knows stream, datagram and raw

  hints.ai_family = fam;
  hints.ai_socktype = (int)h[2];
  hints.ai_protocol = (int)h[3];

#ifdef AI_V4MAPPED
  in_addr v4;
  // Darwin gives a numeric IPv4 address as a mapped one when AF_INET6 is
  // asked for, without AI_ADDRCONFIG.
  if (node && fam == AF_INET6 && !(hints.ai_flags & AI_ADDRCONFIG) &&
      inet_pton(AF_INET, node->c_str(), &v4) == 1) {
    hints.ai_flags |= AI_V4MAPPED;
  }
#endif

  // AI_ADDRCONFIG does not apply to a numeric address on macOS. glibc fails
  // for it on a host that has only the loopback interface.
  in_addr numeric4;
  in6_addr numeric6;
  bool mapped = false;
#ifdef AI_V4MAPPED
  mapped = hints.ai_flags & AI_V4MAPPED;
#endif
  if (node && ((inet_pton(AF_INET, node->c_str(), &numeric4) == 1 &&
                (fam != AF_INET6 || mapped)) ||
               (inet_pton(AF_INET6, node->c_str(), &numeric6) == 1 &&
                fam != AF_INET))) {
    hints.ai_flags &= ~AI_ADDRCONFIG;
  }

  return 0;
}

// getaddrinfo(node, service, hints, out, outsize). 'hints' is null or four
// ints: flags, family, socktype, protocol. The result is a list in the
// program's buffer, in this layout (little endian, as the loader writes it):
//   u32 count, then per entry: u32 family, socktype, protocol, addrlen,
//   namelen; the address (Darwin layout) and the canonical name (with its NUL),
//   each padded to 4 bytes.
// Returns 0 or the EAI code of Darwin.
int64_t NetCall::doGetAddrInfo() {
  std::string node, service;
  bool hasNode = a[0] != 0, hasService = a[1] != 0;

  if (hasNode)
    node = mem.cstring(a[0]);

  if (hasService)
    service = mem.cstring(a[1]);

  addrinfo hints;
  addrinfo *hp = nullptr;

  if (a[2]) {
    if (int64_t r = readHints(a[2], hasNode ? &node : nullptr, hints))
      return r;

    hp = &hints;
  }

  addrinfo *res = nullptr;
  int rc;

  resolve([&] {
    rc = getaddrinfo(hasNode ? node.c_str() : nullptr,
                     hasService ? service.c_str() : nullptr, hp, &res);
  });

  if (rc != 0)
    return darwinGaiError(rc);

  uint32_t count = 0;
  std::vector<uint8_t> out = addrInfoList(res, a[4], count);

  freeaddrinfo(res);

  if (count == 0)
    return 8; // EAI_NONAME: nothing the program can use

  put32(out.data(), count);
  return mem.store(a[3], out.data(), out.size()) ? 0 : -darwin::BAD_ADDRESS;
}

// getnameinfo(addr, addrlen, host, hostlen, serv, servlen, flags)
int64_t NetCall::doGetNameInfo() {
  sockaddr_storage ss;
  socklen_t hl;
  int64_t r = loadAddr(a[0], a[1], ss, hl);

  if (r < 0)
    return r == -darwin::ADDRESS_FAMILY_NOT_SUPPORTED ? 5 : 3;

  uint32_t hostLen = (uint32_t)a[3] > 1025 ? 1025 : (uint32_t)a[3];
  uint32_t servLen = (uint32_t)a[5] > 64 ? 64 : (uint32_t)a[5];
  int flags = (int)(int32_t)a[6];

  if (flags & ~0x13f)
    return 3;

  char host[1025], serv[64];
  int rc;
  auto call = [&] {
    rc = getnameinfo(
        (sockaddr *)&ss, hl, a[2] ? host : nullptr, a[2] ? hostLen : 0,
        a[4] ? serv : nullptr, a[4] ? servLen : 0,
        mapBits(NiFlags, sizeof NiFlags / sizeof NiFlags[0], flags, true));
  };

  // An IPv4 address and a port as numbers need no file.
  if (ss.ss_family == AF_INET && (!a[2] || (flags & 0x2)) &&
      (!a[4] || (flags & 0x8))) {
    call();
  } else {
    resolve(call);
  }

  if (rc != 0)
    return darwinGaiError(rc);

  if (a[2] && !mem.store(a[2], host, strlen(host) + 1))
    return -darwin::BAD_ADDRESS;

  if (a[4] && !mem.store(a[4], serv, strlen(serv) + 1))
    return -darwin::BAD_ADDRESS;

  return 0;
}
