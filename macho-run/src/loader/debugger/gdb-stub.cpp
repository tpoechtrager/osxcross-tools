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

#include "debugger/gdb-stub.h"
#include "core/scheduler.h"
#include "signals/signals.h"
#include "support/color.h"
#include "support/own-descriptors.h"
#include <algorithm>
#include <arpa/inet.h>
#include <cerrno>
#include <climits>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
#include "core/machine.h"

namespace {

const char HexDigits[] = "0123456789abcdef";

std::string toHex(const void *p, size_t n) {
  std::string s;
  const uint8_t *b = (const uint8_t *)p;

  for (size_t i = 0; i < n; i++) {
    s += HexDigits[b[i] >> 4];
    s += HexDigits[b[i] & 15];
  }

  return s;
}

int hexDigit(char c) {
  return c >= '0' && c <= '9'   ? c - '0'
         : c >= 'a' && c <= 'f' ? c - 'a' + 10
         : c >= 'A' && c <= 'F' ? c - 'A' + 10
                                : -1;
}

bool fromHex(const std::string &s, std::vector<uint8_t> &out) {
  if (s.size() % 2)
    return false;

  out.clear();

  for (size_t i = 0; i < s.size(); i += 2) {
    int h = hexDigit(s[i]), l = hexDigit(s[i + 1]);

    if (h < 0 || l < 0)
      return false;

    out.push_back((uint8_t)(h << 4 | l));
  }

  return true;
}

// A hex number at POS; POS moves past it. False when there is none.
bool hexNum(const std::string &s, size_t &pos, uint64_t &v) {
  size_t start = pos;
  v = 0;

  while (pos < s.size() && hexDigit(s[pos]) >= 0)
    v = v << 4 | (uint64_t)hexDigit(s[pos++]);

  return pos > start;
}

// A thread id of the protocol: hex, 0 (any) or -1 (all), both 0 here.
uint64_t threadArg(const std::string &s) {
  if (s.empty() || s == "-1" || s == "0")
    return 0;

  size_t pos = 0;
  uint64_t v = 0;
  hexNum(s, pos, v);
  return v;
}

bool startsWith(const std::string &s, const char *p) {
  return s.compare(0, strlen(p), p) == 0;
}

std::string xmlEscape(const std::string &s) {
  std::string r;

  for (char c : s) {
    r += c == '&'   ? "&amp;"
         : c == '<' ? "&lt;"
         : c == '>' ? "&gt;"
         : c == '"' ? "&quot;"
                    : std::string(1, c);
  }

  return r;
}

std::string absolute(const std::string &p) {
  char buf[PATH_MAX];

  return realpath(p.c_str(), buf) ? std::string(buf) : p;
}

} // namespace

GdbStub::GdbStub(Machine &m, int port) : m(m), port(port) { setupRegs(); }

GdbStub::~GdbStub() { closeConnection(); }

// The registers in the order of GDB's standard target descriptions
// (features/aarch64-core.xml, arm-core.xml, i386/64bit-core.xml, 64bit-sse.xml,
// 32bit-core.xml, 32bit-sse.xml), so that GDB accepts them. LLDB takes the
// DWARF and eh_frame numbers and the generic roles from the attributes.
void GdbStub::setupRegs() {
  const ArchInfo &ai = m.arch();
  auto add = [&](const std::string &n, int bits, const char *type,
                 const char *gen, int dwarf, int eh, int feat) {
    regs.push_back({n, bits, type, gen, dwarf, eh, feat});
  };

  if (ai.a64) {
    features = {"org.gnu.gdb.aarch64.core", "org.gnu.gdb.aarch64.fpu"};

    for (int i = 0; i < 31; i++) {
      add("x" + std::to_string(i), 64, "int",
          i == 29   ? "fp"
          : i == 30 ? "ra"
                    : nullptr,
          i, i, 0);
    }

    add("sp", 64, "data_ptr", "sp", 31, 31, 0);
    add("pc", 64, "code_ptr", "pc", 32, 32, 0);
    add("cpsr", 32, "int", "flags", 33, 33, 0);

    for (int i = 0; i < 32; i++)
      add("v" + std::to_string(i), 128, "uint128", nullptr, 64 + i, 64 + i, 1);

    add("fpsr", 32, "int", nullptr, -1, -1, 1);
    add("fpcr", 32, "int", nullptr, -1, -1, 1);
  } else if (ai.kind == ARCH_ARM32) {
    features = {"org.gnu.gdb.arm.core", "org.gnu.gdb.arm.vfp"};

    for (int i = 0; i < 13; i++) // Darwin's frame pointer is r7
      add("r" + std::to_string(i), 32, "int", i == 7 ? "fp" : nullptr, i, i, 0);

    add("sp", 32, "data_ptr", "sp", 13, 13, 0);
    add("lr", 32, "int", "ra", 14, 14, 0);
    add("pc", 32, "code_ptr", "pc", 15, 15, 0);
    add("cpsr", 32, "int", "flags", -1, -1, 0);

    for (int i = 0; i < 32; i++) {
      add("d" + std::to_string(i), 64, "ieee_double", nullptr, 256 + i, 256 + i,
          1);
    }

    add("fpscr", 32, "int", nullptr, -1, -1, 1);
  } else if (ai.kind == ARCH_X86_64) {
    features = {"org.gnu.gdb.i386.core", "org.gnu.gdb.i386.sse"};
    static const struct {
      const char *n;
      int dwarf;
      const char *gen;
    } Core[] = {{"rax", 0, nullptr}, {"rbx", 3, nullptr}, {"rcx", 2, nullptr},
                {"rdx", 1, nullptr}, {"rsi", 4, nullptr}, {"rdi", 5, nullptr},
                {"rbp", 6, "fp"},    {"rsp", 7, "sp"}};

    for (auto &r : Core) {
      add(r.n, 64, r.dwarf == 7 ? "data_ptr" : "int", r.gen, r.dwarf, r.dwarf,
          0);
    }

    for (int i = 8; i < 16; i++)
      add("r" + std::to_string(i), 64, "int", nullptr, i, i, 0);

    add("rip", 64, "code_ptr", "pc", 16, 16, 0);
    add("eflags", 32, "int", "flags", 49, 49, 0);
    static const char *segs[] = {"cs", "ss", "ds", "es", "fs", "gs"};
    static const int SegDwarf[] = {51, 52, 53, 50, 54, 55};

    for (int i = 0; i < 6; i++)
      add(segs[i], 32, "int", nullptr, SegDwarf[i], SegDwarf[i], 0);

    for (int i = 0; i < 8; i++)
      add("st" + std::to_string(i), 80, "i387_ext", nullptr, 33 + i, 33 + i, 0);

    for (const char *n : {"fctrl", "fstat", "ftag", "fiseg", "fioff", "foseg",
                          "fooff", "fop"}) {
      add(n, 32, "int", nullptr, -1, -1, 0);
    }

    for (int i = 0; i < 16; i++) {
      add("xmm" + std::to_string(i), 128, "uint128", nullptr, 17 + i, 17 + i,
          1);
    }

    add("mxcsr", 32, "int", nullptr, -1, -1, 1);
  } else { // i386: eh_frame of Darwin swaps esp and ebp
    features = {"org.gnu.gdb.i386.core", "org.gnu.gdb.i386.sse"};
    static const struct {
      const char *n;
      int dwarf, eh;
      const char *gen;
    } Core[] = {{"eax", 0, 0, nullptr}, {"ecx", 1, 1, nullptr},
                {"edx", 2, 2, nullptr}, {"ebx", 3, 3, nullptr},
                {"esp", 4, 5, "sp"},    {"ebp", 5, 4, "fp"},
                {"esi", 6, 6, nullptr}, {"edi", 7, 7, nullptr},
                {"eip", 8, 8, "pc"},    {"eflags", 9, 9, "flags"}};

    for (auto &r : Core) {
      add(r.n, 32,
          r.dwarf == 8   ? "code_ptr"
          : r.dwarf == 4 ? "data_ptr"
                         : "int",
          r.gen, r.dwarf, r.eh, 0);
    }

    for (const char *n : {"cs", "ss", "ds", "es", "fs", "gs"})
      add(n, 32, "int", nullptr, -1, -1, 0);

    for (int i = 0; i < 8; i++)
      add("st" + std::to_string(i), 80, "i387_ext", nullptr, 11 + i, 12 + i, 0);

    for (const char *n : {"fctrl", "fstat", "ftag", "fiseg", "fioff", "foseg",
                          "fooff", "fop"}) {
      add(n, 32, "int", nullptr, -1, -1, 0);
    }

    for (int i = 0; i < 8; i++) {
      add("xmm" + std::to_string(i), 128, "uint128", nullptr, 21 + i, 21 + i,
          1);
    }

    add("mxcsr", 32, "int", nullptr, -1, -1, 1);
  }
}

std::string GdbStub::targetXml() {
  const ArchInfo &ai = m.arch();
  std::string x = "<?xml version=\"1.0\"?>\n<!DOCTYPE target SYSTEM "
                  "\"gdb-target.dtd\">\n<target version=\"1.0\">\n";
  x += std::string("<architecture>") +
       (ai.a64                   ? "aarch64"
        : ai.kind == ARCH_ARM32  ? "arm"
        : ai.kind == ARCH_X86_64 ? "i386:x86-64"
                                 : "i386") +
       "</architecture>\n";

  for (size_t f = 0; f < features.size(); f++) {
    x += "<feature name=\"" + features[f] + "\">\n";

    for (size_t i = 0; i < regs.size(); i++) {
      const RegDef &r = regs[i];

      if (r.feature != (int)f)
        continue;

      x += fmt("<reg name=\"%s\" bitsize=\"%d\" regnum=\"%zu\" type=\"%s\" "
               "group=\"%s\"",
               r.name.c_str(), r.bits, i, r.type, f == 0 ? "general" : "float");

      if (r.generic)
        x += fmt(" generic=\"%s\"", r.generic);

      if (r.dwarf >= 0)
        x += fmt(" dwarf_regnum=\"%d\" ehframe_regnum=\"%d\"", r.dwarf, r.eh);

      x += "/>\n";
    }

    x += "</feature>\n";
  }

  return x + "</target>\n";
}

// The dylibs, for GDB (LLDB takes jGetLoadedDynamicLibrariesInfos). GDB 18
// relocates a Mach-O file by <segment address>, which it takes as the address
// of the lowest allocated section (__TEXT,__text); <section> would need one
// address per allocated section. LLDB, if it asks, reads <section address> as
// that of the mach header.
std::string GdbStub::librariesXml() {
  std::string x = "<library-list>\n";
  std::string prog = absolute(m.options().program);

  for (auto &l : imageList()) {
    if (absolute(l.first) == prog) // GDB has the program already
      continue;

    x += "<library name=\"" + xmlEscape(absolute(l.first)) + "\">" +
         (lldb ? fmt("<section address=\"0x%llx\"/>",
                     (unsigned long long)l.second)
               : fmt("<segment address=\"0x%llx\"/>",
                     (unsigned long long)firstSection(l.second))) +
         "</library>\n";
  }

  return x + "</library-list>\n";
}

// The image list of LLDB's macOS dynamic loader
// (jGetLoadedDynamicLibrariesInfos, as debugserver answers it): the mach header
// and the segments, read from guest memory as the image was mapped. ONLY: the
// mach headers to report (empty: all).
std::string GdbStub::imagesJson(const std::vector<uint64_t> &only) {
  std::string j = "{\"images\":[";
  bool first = true;

  for (auto &l : imageList()) {
    uint64_t at = l.second;

    if (!only.empty() && std::find(only.begin(), only.end(), at) == only.end())
      continue;

    uint32_t h[8] = {0};

    if (!m.mem().read(at, h, sizeof h) ||
        (h[0] != 0xfeedfacf && h[0] != 0xfeedface)) {
      continue;
    }

    bool wide = h[0] == 0xfeedfacf;
    std::vector<uint8_t> cmds(h[5]);

    if (!m.mem().read(at + (wide ? 32 : 28), cmds.data(), cmds.size()))
      continue;

    std::string segs, uuid = "00000000-0000-0000-0000-000000000000";

    for (size_t off = 0, k = 0; k < h[4] && off + 8 <= cmds.size(); k++) {
      uint32_t cmd, size;
      memcpy(&cmd, &cmds[off], 4);
      memcpy(&size, &cmds[off + 4], 4);

      if (size < 8 || off + size > cmds.size())
        break;

      const uint8_t *c = &cmds[off];

      if (cmd == 0x1b && size >= 24) { // LC_UUID
        const uint8_t *u = c + 8;
        uuid = fmt("%02X%02X%02X%02X-%02X%02X-%02X%02X-%02X%02X-%02X%02X%02X%"
                   "02X%02X%02X",
                   u[0], u[1], u[2], u[3], u[4], u[5], u[6], u[7], u[8], u[9],
                   u[10], u[11], u[12], u[13], u[14], u[15]);
      } else if ((cmd == 0x19 && size >= 72) || (cmd == 0x1 && size >= 56)) {
        // LC_SEGMENT_64, LC_SEGMENT
        uint64_t v[4];
        uint32_t maxprot;
        char name[17] = {0};
        memcpy(name, c + 8, 16);

        if (cmd == 0x19) {
          memcpy(v, c + 24, 32);
          memcpy(&maxprot, c + 56, 4);
        } else {
          for (int i = 0; i < 4; i++) {
            uint32_t x;
            memcpy(&x, c + 24 + 4 * i, 4);
            v[i] = x;
          }

          memcpy(&maxprot, c + 40, 4);
        }

        // LLDB never reads inside __PAGEZERO, but macho-run keeps the stacks
        // and part of the heap below 4 GB, inside the __PAGEZERO of a 64-bit
        // program: report only the part that stays unmapped.
        if (!strcmp(name, "__PAGEZERO") && v[0] + v[1] > HeapBase)
          v[1] = v[0] < HeapBase ? HeapBase - v[0] : 0;

        segs += fmt("%s{\"name\":\"%s\",\"vmaddr\":%llu,\"vmsize\":%llu,"
                    "\"fileoff\":%llu,\"filesize\":%llu,"
                    "\"maxprot\":%u}",
                    segs.empty() ? "" : ",", name, (unsigned long long)v[0],
                    (unsigned long long)v[1], (unsigned long long)v[2],
                    (unsigned long long)v[3], maxprot);
      }

      off += size;
    }

    std::string path;

    for (char ch : absolute(l.first)) {
      path +=
          ch == '"' || ch == '\\' ? std::string("\\") + ch : std::string(1, ch);
    }

    j += fmt("%s{\"load_address\":%llu,\"mod_date\":0,\"pathname\":\"%s\","
             "\"uuid\":\"%s\",\"mach_header\":{"
             "\"magic\":%u,\"cputype\":%u,\"cpusubtype\":%u,\"filetype\":%u,"
             "\"flags\":%u,\"ncmds\":%u,"
             "\"sizeofcmds\":%u},\"segments\":[%s]}",
             first ? "" : ",", (unsigned long long)at, path.c_str(),
             uuid.c_str(), h[0], h[1], h[2], h[3], h[6], h[4], h[5],
             segs.c_str());
    first = false;
  }

  return j + "]}";
}

std::vector<std::pair<std::string, uint64_t>> GdbStub::imageList() {
  std::vector<std::pair<std::string, uint64_t>> list;

  if (m.dynLoader()) {
    for (Image *img : m.dynLoader()->imageList())
      if (img->loaded)
        list.push_back({img->path, img->base + img->slide});
  }

  if (!m.programInfo().libPath.empty())
    list.push_back({m.programInfo().libPath, m.programInfo().libHeader});

  return list;
}

// The address of the first section of the image whose mach header is at HEADER
// (__TEXT,__text), as loaded.
uint64_t GdbStub::firstSection(uint64_t header) {
  uint32_t h[8] = {0};

  if (!m.mem().read(header, h, sizeof h) ||
      (h[0] != 0xfeedfacf && h[0] != 0xfeedface)) {
    return header;
  }

  bool wide = h[0] == 0xfeedfacf;
  std::vector<uint8_t> cmds(h[5]);

  if (!m.mem().read(header + (wide ? 32 : 28), cmds.data(), cmds.size()))
    return header;

  uint64_t textVm = 0, first = 0;
  bool haveText = false, haveFirst = false;

  for (size_t off = 0, k = 0; k < h[4] && off + 8 <= cmds.size(); k++) {
    uint32_t cmd, size;
    memcpy(&cmd, &cmds[off], 4);
    memcpy(&size, &cmds[off + 4], 4);

    if (size < 8 || off + size > cmds.size())
      break;

    if ((cmd == 0x19 && size >= 72) || (cmd == 0x1 && size >= 56)) {
      const uint8_t *c = &cmds[off];
      uint64_t vm = 0, sect = 0;
      uint32_t nsects = 0;

      if (cmd == 0x19) {
        memcpy(&vm, c + 24, 8);
        memcpy(&nsects, c + 64, 4);

        if (nsects && size >= 72 + 80)
          memcpy(&sect, c + 72 + 32, 8);
      } else {
        uint32_t v32 = 0, s32 = 0;
        memcpy(&v32, c + 24, 4);
        memcpy(&nsects, c + 48, 4);

        if (nsects && size >= 56 + 68)
          memcpy(&s32, c + 56 + 32, 4);

        vm = v32;
        sect = s32;
      }

      if (!strncmp((const char *)c + 8, "__TEXT", 16)) {
        textVm = vm;
        haveText = true;
      }

      if (nsects && !haveFirst) {
        first = sect;
        haveFirst = true;
      }
    }

    off += size;
  }

  return haveText && haveFirst ? header + (first - textVm) : header;
}

uint64_t GdbStub::imagesSignature() {
  uint64_t s = 1;

  if (m.dynLoader())
    for (Image *img : m.dynLoader()->imageList())
      s = s * 1000003 + (img->loaded ? img->base + img->slide : 0);

  return s;
}

void GdbStub::waitForDebugger() {
  // Not inherited by the programs that the guest starts (fcntl: macOS has no
  // SOCK_CLOEXEC).
  listenFd = loaderFd(socket(AF_INET, SOCK_STREAM, 0));

  if (listenFd < 0)
    throw Fail(2, std::string("--gdb: socket: ") + strerror(errno));

  fcntl(listenFd, F_SETFD, FD_CLOEXEC);

  int one = 1;
  setsockopt(listenFd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
  sockaddr_in sa = {};
  sa.sin_family = AF_INET;
  sa.sin_port = htons((uint16_t)port);
  sa.sin_addr.s_addr = htonl(INADDR_LOOPBACK);

  if (bind(listenFd, (sockaddr *)&sa, sizeof sa) != 0 ||
      listen(listenFd, 1) != 0) {
    throw Fail(2, fmt("--gdb: cannot listen on 127.0.0.1:%d: %s", port,
                      strerror(errno)));
  }

  socklen_t len = sizeof sa;
  getsockname(listenFd, (sockaddr *)&sa, &len);
  port = ntohs(sa.sin_port);
  fprintf(stderr, "%s waiting for a debugger on 127.0.0.1:%d\n",
          color::Style().note("macho-run:").c_str(), port);
  fflush(stderr);

  do {
    fd = accept(listenFd, nullptr, nullptr);
  } while (fd < 0 && errno == EINTR);

  fd = loaderFd(fd);
  close(listenFd);
  listenFd = -1;

  if (fd < 0)
    throw Fail(2, std::string("--gdb: accept: ") + strerror(errno));

  fcntl(fd, F_SETFD, FD_CLOEXEC);
  setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof one);

  // The program stops before its first instruction.
  stopSig = 5;
  stopReason = nullptr;
  stopThread = m.scheduler().currentId();
  stopPending = true;
}

void GdbStub::closeConnection() {
  if (fd >= 0) {
    close(fd);
    fd = -1;
  }

  if (listenFd >= 0) {
    close(listenFd);
    listenFd = -1;
  }
}

void GdbStub::forked() {
  // The child must not talk on the parent's connection, nor stop at the
  // parent's breakpoints.
  for (uint64_t a : breakpoints)
    m.cpu().setBreakpoint(a, false);

  breakpoints.clear();
  dropWatchpoints();
  stopPending = stepping = false;
  closeConnection();
}

void GdbStub::exited(int status, int sig) {
  if (fd < 0)
    return;

  send(sig ? fmt("X%02x", sig & 0xff) : fmt("W%02x", status & 0xff));
  closeConnection();
}

// Reads one packet. Acks, and 0x03 while the program is stopped, are skipped.
// False: the connection is gone.
bool GdbStub::readPacket(std::string &out) {
  enum { IDLE, BODY, SUM1, SUM2 } st = IDLE;
  std::string body;
  bool esc = false;

  for (;;) {
    char c;
    ssize_t n = recv(fd, &c, 1, 0);

    if (n < 0 && errno == EINTR)
      continue;

    if (n <= 0)
      return false;

    switch (st) {
    case IDLE:
      if (c == '$') {
        st = BODY;
        body.clear();
      }

      break;

    case BODY:
      if (c == '#') {
        st = SUM1;
      } else if (esc) {
        body += (char)(c ^ 0x20);
        esc = false;
      } else if (c == '}') {
        esc = true;
      } else {
        body += c;
      }

      break;

    case SUM1:
      st = SUM2;
      break;

    case SUM2:
      if (!noAck) {
        ssize_t w = ::send(fd, "+", 1, 0);
        (void)w;
      }

      out = body;
      return true;
    }
  }
}

void GdbStub::send(const std::string &payload) {
  if (fd < 0)
    return;

  std::string pkt = "$";
  unsigned sum = 0;

  for (char c : payload) {
    if (c == '$' || c == '#' || c == '}' || c == '*') {
      pkt += '}';
      pkt += (char)(c ^ 0x20);
      sum += (uint8_t)'}' + (uint8_t)(c ^ 0x20);
    } else {
      pkt += c;
      sum += (uint8_t)c;
    }
  }

  pkt += fmt("#%02x", sum & 0xff);

  for (int tries = 0; tries < 3; tries++) {
    size_t off = 0;

    while (off < pkt.size()) {
      // the loader ignores SIGPIPE
      ssize_t w = ::send(fd, pkt.data() + off, pkt.size() - off, 0);

      if (w < 0 && errno == EINTR)
        continue;

      if (w <= 0) {
        closeConnection();
        return;
      }

      off += (size_t)w;
    }

    if (noAck)
      return;

    char c = 0;

    while (recv(fd, &c, 1, 0) == 1 && c != '+' && c != '-') {
    }

    if (c != '-')
      return;
  }
}

std::string GdbStub::stopReply(uint64_t thread) {
  bool current = thread == stopThread;
  std::string s = fmt("T%02xthread:%llx;", current ? stopSig : 0,
                      (unsigned long long)thread);

  if (threadList) {
    s += "threads:";
    bool first = true;

    for (uint64_t id : m.scheduler().threadIds()) {
      s += fmt(first ? "%llx" : ",%llx", (unsigned long long)id);
      first = false;
    }

    s += ";";
  }

  // GDB reads the list again (qXfer:libraries) when it sees this. LLDB asks for
  // the images at every stop itself (jGetLoadedDynamicLibrariesInfos); its
  // loading in the middle of the first stop would be lost.
  if (current && !lldb && imagesSignature() != imagesSeen) {
    imagesSeen = imagesSignature();
    s += "library:;";
  }

  if (current && stopReason && !strcmp(stopReason, "watchpoint")) {
    // The kind of the watchpoint that the access hit: a write is "watch", a
    // read "rwatch" or "awatch".
    const char *kind = "watch";

    if (watchType == 2) {
      kind = "awatch";

      for (auto &w : watchpoints) {
        if (std::get<2>(w) == 2 && std::get<0>(w) <= watchAddr &&
            watchAddr < std::get<0>(w) + std::get<1>(w)) {
          kind = "rwatch";
        }
      }
    }

    s += fmt("%s:%llx;", kind, (unsigned long long)watchAddr);
  } else if (current && stopReason) {
    if (!strcmp(stopReason, "breakpoint") && swbreak)
      s += "swbreak:;";

    s += std::string("reason:") + stopReason + ";";
  }

  return s;
}

void GdbStub::pollInterrupt() {
  pollfd p = {fd, POLLIN, 0};

  while (fd >= 0 && poll(&p, 1, 0) == 1 && (p.revents & POLLIN)) {
    char c;

    if (recv(fd, &c, 1, 0) != 1) {
      // The debugger went away: the program runs on without it.
      for (uint64_t a : breakpoints)
        m.cpu().setBreakpoint(a, false);

      breakpoints.clear();
      dropWatchpoints();
      closeConnection();
      return;
    }

    if (c == 3)
      interrupted = true;
  }
}

void GdbStub::beforeRun(uint64_t &start, uint64_t &count, uint64_t &timeoutUs) {
  if (fd < 0)
    return;

  if (stopPending) {
    m.cpu().setReg(Reg::PC,
                   start); // before the first run, the CPU has no pc yet
    stopThread = m.scheduler().currentId();
    serve();
    start = m.reg(Reg::PC);

    if (fd < 0)
      return;

    // A fault of faultLater that the debugger passes on goes to the program
    // now, as without a debugger.
    if (hasLaterFault) {
      hasLaterFault = false;

      if (resumeSig) {
        m.signals().faultLater(laterFault);
        m.signals().runLoopPoint(true);
        start = m.reg(Reg::PC);
      }
    }

    // The thread continues from the breakpoint it stopped at.
    m.cpu().skipBreakpointOnce(start &
                               (m.arch().kind == ARCH_ARM32 ? ~1ull : ~0ull));
  }

  if (stepping)
    count = 1;

  // Short runs, so that an interrupt (0x03) from the debugger is seen while the
  // program runs.
  const uint64_t slice = 200000;
  timeoutUs = timeoutUs ? std::min(timeoutUs, slice) : slice;
}

bool GdbStub::afterRun() {
  if (fd < 0)
    return false;

  pollInterrupt();
  uint64_t hit = m.cpu().breakpointHit();
  bool stop = false;

  // A system call that blocked the thread or created one goes through the
  // scheduler first; a breakpoint that was not executed is hit again when the
  // thread runs.
  if (m.scheduler().pendingSwitch()) {
    if (stepping) {
      stepping = false;
      stopSig = 5;
      stopReason = "trace";
      stopPending = true; // reported in the thread that runs next
    }

    return false;
  }

  if (hasLaterFault) {
    stopSig = laterFault.sig;
    stopReason = nullptr; // the debugger names the signal
    stop = true;
  } else if (hit != ~0ull) {
    stopSig = 5;
    stopReason = "breakpoint";
    stop = true;
  } else if (m.cpu().watchpointHit(watchAddr, watchType)) {
    stopSig = 5;
    stopReason = "watchpoint";
    stop = true;
  } else if (stepping) {
    stopSig = 5;
    stopReason = "trace";
    stop = true;
  } else if (imagesStop) {
    stopSig = 5;
    stopReason = nullptr;
    stop = true;
  } else if (interrupted) {
    stopSig = 2;
    stopReason = "signal";
    stop = true;
  }

  if (stop) {
    stepping = interrupted = imagesStop = false;
    stopThread = m.scheduler().currentId();
    stopPending = true;
  }

  return stop;
}

bool GdbStub::fault(const Fault &f) {
  if (fd < 0 || !f.sig)
    return false;

  stepping = interrupted = false;
  stopSig = f.sig;
  stopReason = nullptr; // the debugger names the signal
  stopThread = m.scheduler().currentId();
  stopPending = true;
  serve();
  return fd >= 0 && resumeSig == 0;
}

bool GdbStub::faultLater(const Fault &f) {
  if (fd < 0)
    return false;

  hasLaterFault = true;
  laterFault = f;
  m.cpu().stop();
  return true;
}

// Serves packets until the debugger resumes the program (or detaches).
void GdbStub::serve() {
  stopPending = false;
  regThread = 0;

  // The first stop is the answer to "?", which the debugger sends first.
  if (stopSig && !firstStop)
    send(stopReply(stopThread));

  firstStop = false;

  std::string p;

  while (fd >= 0 && readPacket(p)) {
    bool resume = false;

    if (!handle(p, resume))
      send("");

    if (resume)
      return;
  }

  // The debugger went away: the program runs on without breakpoints.
  for (uint64_t a : breakpoints)
    m.cpu().setBreakpoint(a, false);

  breakpoints.clear();
  dropWatchpoints();
  stepping = false;
  resumeSig = 0;
  closeConnection();
}

bool GdbStub::regIO(uint64_t thread, size_t n, std::vector<uint8_t> &v,
                    bool write) {
  const RegDef &r = regs[n];
  v.resize((size_t)r.bits / 8);
  bool ok = false;

  if (!write)
    std::fill(v.begin(), v.end(), 0);

  bool found = m.scheduler().withThread(thread ? thread : stopThread, [&] {
    ok = m.cpu().debugReg(r.name, v.data(), v.size(), write);
  });

  return found && (ok || !write);
}

std::string GdbStub::readRegs(uint64_t thread) {
  std::string s;

  for (size_t i = 0; i < regs.size(); i++) {
    std::vector<uint8_t> v;
    regIO(thread, i, v, false);
    s += toHex(v.data(), v.size());
  }

  return s;
}

bool GdbStub::writeRegs(uint64_t thread, const std::string &hex) {
  std::vector<uint8_t> all;

  if (!fromHex(hex, all))
    return false;

  size_t off = 0;

  for (size_t i = 0; i < regs.size() && off < all.size(); i++) {
    size_t n = (size_t)regs[i].bits / 8;

    if (off + n > all.size())
      break;

    std::vector<uint8_t> v(all.begin() + off, all.begin() + off + n);
    regIO(thread, i, v, true);
    off += n;
  }

  return true;
}

// The reply to qXfer:...:read: "m" and a part of DATA, or "l" and the last
// part.
std::string GdbStub::xfer(const std::string &data, const std::string &range) {
  size_t pos = 0;
  uint64_t off = 0, len = 0;

  if (!hexNum(range, pos, off) || pos >= range.size() || range[pos++] != ',' ||
      !hexNum(range, pos, len)) {
    return "E01";
  }

  if (off >= data.size())
    return "l";

  std::string part = data.substr(off, len);
  return (off + part.size() >= data.size() ? "l" : "m") + part;
}

bool GdbStub::setBreakpoint(uint64_t addr, bool on) {
  auto it = std::find(breakpoints.begin(), breakpoints.end(), addr);

  if (on) {
    if (it == breakpoints.end()) {
      if (!m.cpu().setBreakpoint(addr, true))
        return false;

      breakpoints.push_back(addr);
    }
  } else if (it != breakpoints.end()) {
    m.cpu().setBreakpoint(addr, false);
    breakpoints.erase(it);
  }

  return true;
}

// c, s, C, S and the actions of vCont for THREAD (0: the stopped one). True
// when the program resumes.
bool GdbStub::resumeAction(char action, int sig, uint64_t thread, uint64_t addr,
                           bool hasAddr) {
  if (thread && thread != m.scheduler().currentId() &&
      !m.scheduler().selectThread(thread))
    return false;

  if (hasAddr)
    m.cpu().setReg(Reg::PC, addr);

  resumeSig = sig;
  stepping = action == 's' || action == 'S';
  stopSig = 0;
  stopReason = nullptr;
  return true;
}

// Handles one packet. False: not supported (the reply is empty). RESUME: the
// program runs on.
bool GdbStub::handle(const std::string &p, bool &resume) {
  if (p.empty())
    return false;

  const ArchInfo &ai = m.arch();
  std::string arg = p.substr(1);

  switch (p[0]) {
  case '?':
    send(stopReply(stopThread));
    return true;

  // Hg, Hc: the thread of the register packets; Hc is taken from vCont, c and s
  case 'H':
    if (p.size() >= 2 && p[1] == 'g') {
      uint64_t t = threadArg(p.substr(2));
      std::vector<uint64_t> ids = m.scheduler().threadIds();

      if (t && std::find(ids.begin(), ids.end(), t) == ids.end()) {
        send("E01");
        return true;
      }

      regThread = t;
    }

    send("OK");
    return true;

  case 'T': { // is the thread alive
    std::vector<uint64_t> ids = m.scheduler().threadIds();
    send(std::find(ids.begin(), ids.end(), threadArg(arg)) != ids.end()
             ? "OK"
             : "E01");
    return true;
  }

  case 'g':
    send(readRegs(regThread));
    return true;

  case 'G':
    send(writeRegs(regThread, arg) ? "OK" : "E01");
    return true;

  case 'p': {
    size_t pos = 0;
    uint64_t n = 0;
    std::vector<uint8_t> v;

    if (!hexNum(arg, pos, n) || n >= regs.size()) {
      send("E01");
      return true;
    }

    uint64_t t = regThread;

    if (arg.compare(pos, 8, ";thread:") == 0)
      t = threadArg(arg.substr(pos + 8, arg.find(';', pos + 8) - pos - 8));

    regIO(t, (size_t)n, v, false);
    send(toHex(v.data(), v.size()));
    return true;
  }

  case 'P': {
    size_t pos = 0, eq = arg.find('=');
    uint64_t n = 0;
    std::vector<uint8_t> v;

    if (eq == std::string::npos || !hexNum(arg, pos, n) || n >= regs.size() ||
        !fromHex(arg.substr(eq + 1, arg.find(';', eq) - eq - 1), v) ||
        v.size() != (size_t)regs[n].bits / 8) {
      send("E01");
      return true;
    }

    send(regIO(regThread, (size_t)n, v, true) ? "OK" : "E01");
    return true;
  }

  case 'm': {
    size_t pos = 0;
    uint64_t addr = 0, len = 0;

    if (!hexNum(arg, pos, addr) || pos >= arg.size() || arg[pos++] != ',' ||
        !hexNum(arg, pos, len)) {
      send("E01");
      return true;
    }

    len = std::min<uint64_t>(len, 0x10000);
    std::vector<uint8_t> buf((size_t)len);
    size_t got = 0;

    // A read that crosses into an unmapped page returns what it could read.
    while (got < len) {
      size_t n = (size_t)std::min<uint64_t>(len - got,
                                            0x1000 - ((addr + got) & 0xfff));

      if (!m.mem().read(addr + got, buf.data() + got, n))
        break;

      got += n;
    }

    send(got || !len ? toHex(buf.data(), got) : "E14");
    return true;
  }

  case 'M': {
    size_t pos = 0, colon = arg.find(':');
    uint64_t addr = 0, len = 0;
    std::vector<uint8_t> v;

    if (colon == std::string::npos || !hexNum(arg, pos, addr) ||
        arg[pos++] != ',' || !hexNum(arg, pos, len) ||
        !fromHex(arg.substr(colon + 1), v) || v.size() != len) {
      send("E01");
      return true;
    }

    send(m.mem().write(addr, v.data(), v.size()) ? "OK" : "E14");
    return true;
  }

  case 'Z':
  case 'z': {
    // Software (0) and hardware (1) breakpoints are both code hooks of the CPU,
    // watchpoints (2 write, 3 read, 4 access) memory hooks.
    if (p.size() < 3 || p[1] < '0' || p[1] > '4' || p[2] != ',')
      return false;

    size_t pos = 3;
    uint64_t addr = 0, len = 0;

    if (!hexNum(p, pos, addr)) {
      send("E01");
      return true;
    }

    if (p[1] >= '2') {
      if (pos >= p.size() || p[pos++] != ',' || !hexNum(p, pos, len)) {
        send("E01");
        return true;
      }

      int type = p[1] == '2' ? 1 : p[1] == '3' ? 2 : 3;
      bool ok = m.cpu().setWatchpoint(addr, len, type, p[0] == 'Z');

      if (ok) {
        auto w = std::make_tuple(addr, len, type);
        auto it = std::find(watchpoints.begin(), watchpoints.end(), w);

        if (p[0] == 'Z' && it == watchpoints.end())
          watchpoints.push_back(w);
        else if (p[0] == 'z' && it != watchpoints.end())
          watchpoints.erase(it);
      }

      send(ok ? "OK" : "E01");
      return true;
    }

    send(setBreakpoint(addr & (ai.kind == ARCH_ARM32 ? ~1ull : ~0ull),
                       p[0] == 'Z')
             ? "OK"
             : "E01");
    return true;
  }

  case 'c':
  case 's':
  case 'C':
  case 'S': {
    size_t pos = 0;
    uint64_t sig = 0, addr = 0;
    bool hasAddr = false;

    if (p[0] == 'C' || p[0] == 'S') {
      hexNum(arg, pos, sig);

      if (pos < arg.size() && arg[pos] == ';')
        pos++;
    }

    hasAddr = hexNum(arg, pos, addr);
    resume = resumeAction(p[0], (int)sig, 0, addr, hasAddr);

    if (!resume)
      send("E01");

    return true;
  }

  case 'k':
    send("X09");
    closeConnection();
    throw Fail(137, "killed by the debugger");

  case 'D':
    for (uint64_t a : breakpoints)
      m.cpu().setBreakpoint(a, false);

    breakpoints.clear();
    dropWatchpoints();
    send("OK");
    closeConnection();
    resumeSig = 0;
    stepping = false;
    resume = true;
    return true;

  default:
    break;
  }

  if (p == "vCont?") {
    send("vCont;c;C;s;S");
    return true;
  }

  if (startsWith(p, "vCont;")) {
    // All-stop on one CPU: the first action that steps decides; otherwise the
    // program continues. A signal goes with the action of the stopped thread.
    char act = 'c';
    int sig = 0;
    uint64_t thread = 0;
    size_t pos = 6;

    while (pos < p.size()) {
      size_t end = p.find(';', pos);
      std::string a = p.substr(pos, end == std::string::npos ? std::string::npos
                                                             : end - pos);
      pos = end == std::string::npos ? p.size() : end + 1;

      if (a.empty())
        continue;

      uint64_t t = 0, s = 0;
      size_t colon = a.find(':'), q = 1;

      if (colon != std::string::npos)
        t = threadArg(a.substr(colon + 1));

      if (a[0] == 'C' || a[0] == 'S')
        hexNum(a, q, s);

      if (a[0] == 's' || a[0] == 'S') {
        act = a[0];
        thread = t;
        sig = (int)s;
        break;
      }

      if ((a[0] == 'C') && (t == 0 || t == stopThread)) {
        act = 'C';
        sig = (int)s;
      }
    }

    resume = resumeAction(act, sig, thread, 0, false);

    if (!resume)
      send("E01");

    return true;
  }

  if (startsWith(p, "qSupported")) {
    swbreak = p.find("swbreak+") != std::string::npos;
    send("PacketSize=4000;qXfer:features:read+;qXfer:libraries:read+;"
         "QStartNoAckMode+;swbreak+;hwbreak+;"
         "vContSupported+");
    return true;
  }

  if (p == "QStartNoAckMode") {
    send("OK");
    noAck = true;
    return true;
  }

  if (p == "QListThreadsInStopReply") {
    threadList = true;
    send("OK");
    return true;
  }

  if (p == "qHostInfo" || p == "qProcessInfo") {
    lldb = true;
    const char *os = ai.x86 ? "macosx"
                     : ai.kind == ARCH_ARM64_32 ||
                             (m.programInfo().cpuSubtype & 0xffffff) == ARM_V7K
                         ? "watchos"
                         : "ios";
    bool proc = p == "qProcessInfo";
    std::string r =
        proc ? fmt("pid:%x;parent-pid:%x;real-uid:%x;real-gid:%x;cputype:%x;"
                   "cpusubtype:%x;",
                   getpid(), getppid(), getuid(), getgid(),
                   m.programInfo().cpuType, m.programInfo().cpuSubtype)
             : fmt("cputype:%u;cpusubtype:%u;", m.programInfo().cpuType,
                   m.programInfo().cpuSubtype);

    if (m.arm64e()) // LLDB ignores the signature in the bits above
      r += "addressing_bits:47;";

    r += fmt("ostype:%s;vendor:apple;endian:little;ptrsize:%d;", os, ai.ws);

    // An OS version selects LLDB's dynamic loader that asks the stub for the
    // images (jGetLoadedDynamicLibrariesInfos) instead of looking for the data
    // of dyld in memory, which macho-run does not have.
    if (!proc) {
      r += "os_version:26.0;";
      // The stub stops after the access: LLDB must not step over the
      // instruction again.
      r += "watchpoint_exceptions_received:after;";
    }

    send(r);
    return true;
  }

  if (startsWith(p, "jGetLoadedDynamicLibrariesInfos:")) {
    std::string a = p.substr(strlen("jGetLoadedDynamicLibrariesInfos:"));

    if (a.empty()) { // does the stub have it
      send("OK");
      return true;
    }

    // {"solib_addresses":[A,B,...]} asks for some images, anything else for
    // all.
    std::vector<uint64_t> only;
    size_t at = a.find("\"solib_addresses\"");

    if (at != std::string::npos) {
      size_t pos = a.find('[', at), end = a.find(']', at);

      while (pos != std::string::npos && pos < end) {
        pos++;
        only.push_back(strtoull(a.c_str() + pos, nullptr, 10));
        pos = a.find(',', pos);
      }
    }

    send(imagesJson(only));
    return true;
  }

  if (p == "qC") {
    send(fmt("QC%llx", (unsigned long long)stopThread));
    return true;
  }

  if (p == "qfThreadInfo") {
    std::string r = "m";

    for (uint64_t id : m.scheduler().threadIds())
      r += fmt(r.size() > 1 ? ",%llx" : "%llx", (unsigned long long)id);

    send(r);
    return true;
  }

  if (p == "qsThreadInfo") {
    send("l");
    return true;
  }

  if (startsWith(p, "qThreadStopInfo")) {
    uint64_t t = threadArg(p.substr(15));
    send(stopReply(t ? t : stopThread));
    return true;
  }

  if (p == "qAttached") {
    send("1");
    return true;
  }

  if (startsWith(p, "qSymbol")) {
    send("OK");
    return true;
  }

  if (startsWith(p, "qXfer:features:read:target.xml:")) {
    send(
        xfer(targetXml(), p.substr(strlen("qXfer:features:read:target.xml:"))));
    return true;
  }

  if (startsWith(p, "qXfer:libraries:read::")) {
    imagesSeen = imagesSignature();
    send(xfer(librariesXml(), p.substr(strlen("qXfer:libraries:read::"))));
    return true;
  }

  return false;
}

void GdbStub::dropWatchpoints() {
  for (auto &w : watchpoints) {
    m.cpu().setWatchpoint(std::get<0>(w), std::get<1>(w), std::get<2>(w),
                          false);
  }

  watchpoints.clear();
}

void GdbStub::imagesChanged() {
  if (fd >= 0 && !lldb && imagesSignature() != imagesSeen) {
    imagesStop = true;
    m.cpu().stop();
  }
}
