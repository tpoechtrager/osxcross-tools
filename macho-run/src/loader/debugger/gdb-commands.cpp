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

#include "core/machine.h"
#include "core/scheduler.h"
#include "debugger/gdb-protocol.h"
#include "debugger/gdb-stub.h"
#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <unistd.h>

using namespace gdbproto;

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

void GdbStub::setThread(const std::string &p) {
  // Hg names the thread of the register packets; the thread of Hc is ignored,
  // vCont, c and s say what runs. Without an id, both mean any thread.
  uint64_t t = 0;
  bool ok = p.size() <= 2 || threadArg(p.substr(2), t);

  if (ok && p.size() >= 2 && p[1] == 'g') {
    std::vector<uint64_t> ids = m.scheduler().threadIds();
    ok = !t || std::find(ids.begin(), ids.end(), t) != ids.end();

    if (ok)
      regThread = t;
  }

  connection.send(ok ? "OK" : "E01");
}

void GdbStub::threadAlive(const std::string &arg) {
  std::vector<uint64_t> ids = m.scheduler().threadIds();
  uint64_t t = 0;
  connection.send(threadArg(arg, t) &&
                          std::find(ids.begin(), ids.end(), t) != ids.end()
                      ? "OK"
                      : "E01");
}

// The thread of p and P: that of ";thread:" behind 'pos', else that of Hg.
bool GdbStub::registerThread(const std::string &arg, size_t pos,
                             uint64_t &t) const {
  const size_t at = arg.find(";thread:", pos);
  t = regThread;

  return at == std::string::npos ||
         threadArg(arg.substr(at + 8, arg.find(';', at + 8) - at - 8), t);
}

void GdbStub::readRegister(const std::string &arg) {
  size_t pos = 0;
  uint64_t n = 0;
  std::vector<uint8_t> v;

  if (!hexNum(arg, pos, n) || n >= regs.size()) {
    connection.send("E01");
    return;
  }

  uint64_t t = 0;
  const bool found =
      registerThread(arg, pos, t) && regIO(t, (size_t)n, v, false);
  connection.send(found ? toHex(v.data(), v.size()) : "E01");
}

void GdbStub::writeRegister(const std::string &arg) {
  size_t pos = 0, eq = arg.find('=');
  uint64_t n = 0;
  std::vector<uint8_t> v;

  if (eq == std::string::npos || !hexNum(arg, pos, n) || n >= regs.size() ||
      !fromHex(arg.substr(eq + 1, arg.find(';', eq) - eq - 1), v) ||
      v.size() != (size_t)regs[n].bits / 8) {
    connection.send("E01");
    return;
  }

  uint64_t t = 0;
  const bool done = registerThread(arg, eq, t) && regIO(t, (size_t)n, v, true);
  connection.send(done ? "OK" : "E01");
}

void GdbStub::readMemory(const std::string &arg) {
  size_t pos = 0;
  uint64_t addr = 0, len = 0;

  if (!hexNum(arg, pos, addr) || pos >= arg.size() || arg[pos++] != ',' ||
      !hexNum(arg, pos, len)) {
    connection.send("E01");
    return;
  }

  len = std::min<uint64_t>(len, 0x10000);
  std::vector<uint8_t> buf((size_t)len);
  size_t got = 0;

  // A read that crosses into an unmapped page returns what it could read.
  while (got < len) {
    size_t n =
        (size_t)std::min<uint64_t>(len - got, 0x1000 - ((addr + got) & 0xfff));

    if (!m.mem().read(addr + got, buf.data() + got, n))
      break;

    got += n;
  }

  connection.send(got || !len ? toHex(buf.data(), got) : "E14");
}

void GdbStub::writeMemory(const std::string &arg) {
  size_t pos = 0, colon = arg.find(':');
  uint64_t addr = 0, len = 0;
  std::vector<uint8_t> v;

  if (colon == std::string::npos || !hexNum(arg, pos, addr) ||
      arg[pos++] != ',' || !hexNum(arg, pos, len) ||
      !fromHex(arg.substr(colon + 1), v) || v.size() != len) {
    connection.send("E01");
    return;
  }

  connection.send(m.mem().write(addr, v.data(), v.size()) ? "OK" : "E14");
}

bool GdbStub::changeBreakpoint(const std::string &p) {
  // Software (0) and hardware (1) breakpoints are both code hooks of the CPU,
  // watchpoints (2 write, 3 read, 4 access) memory hooks.
  const ArchInfo &ai = m.arch();

  if (p.size() < 3 || p[1] < '0' || p[1] > '4' || p[2] != ',')
    return false;

  size_t pos = 3;
  uint64_t addr = 0, len = 0;

  if (!hexNum(p, pos, addr)) {
    connection.send("E01");
    return true;
  }

  if (p[1] >= '2') {
    if (pos >= p.size() || p[pos++] != ',' || !hexNum(p, pos, len)) {
      connection.send("E01");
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

    connection.send(ok ? "OK" : "E01");
    return true;
  }

  connection.send(
      setBreakpoint(addr & (ai.kind == ARCH_ARM32 ? ~1ull : ~0ull), p[0] == 'Z')
          ? "OK"
          : "E01");
  return true;
}

bool GdbStub::continuePacket(char action, const std::string &arg) {
  size_t pos = 0;
  uint64_t sig = 0, addr = 0;
  bool hasAddr = false;

  if (action == 'C' || action == 'S') {
    hexNum(arg, pos, sig);

    if (pos < arg.size() && arg[pos] == ';')
      pos++;
  }

  hasAddr = hexNum(arg, pos, addr);
  bool resume = resumeAction(action, (int)sig, 0, addr, hasAddr);

  if (!resume)
    connection.send("E01");

  return resume;
}

void GdbStub::killProgram() {
  connection.send("X09");
  connection.closeSockets();
  throw Fail(137, "killed by the debugger");
}

void GdbStub::detach() {
  for (uint64_t a : breakpoints)
    m.cpu().setBreakpoint(a, false);

  breakpoints.clear();
  dropWatchpoints();
  connection.send("OK");
  connection.closeSockets();
  resumeSig = 0;
  stepping = false;
}

namespace {

// One action of vCont: c, s, or C and S with a signal, each for all threads or
// ":" and one thread.
bool parseAction(const std::string &a, char &act, int &sig, uint64_t &thread) {
  size_t pos = 1;
  uint64_t s = 0;

  if (a.empty() || !strchr("csCS", a[0]))
    return false;

  if ((a[0] == 'C' || a[0] == 'S') && !hexNum(a, pos, s))
    return false;

  if (pos < a.size() && a[pos] != ':')
    return false;

  act = a[0];
  sig = (int)s;
  thread = 0;
  return pos >= a.size() || threadArg(a.substr(pos + 1), thread);
}

} // namespace

bool GdbStub::resumeThreads(const std::string &p) {
  // All-stop on one CPU: a thread gets the leftmost action that matches it. A
  // step of any thread decides; otherwise the program continues. A signal goes
  // with the action of the stopped thread.
  char act = 'c';
  int sig = 0;
  uint64_t thread = 0;
  bool steps = false, valid = true;
  // threads with an action, all of them after one without a thread
  std::vector<uint64_t> matched;
  bool all = false;

  // An action that the stub does not know must not resume the program.
  for (size_t pos = 6; valid && pos <= p.size();) {
    const size_t end = std::min(p.find(';', pos), p.size());
    char a = 0;
    int s = 0;
    uint64_t t = 0;
    valid = parseAction(p.substr(pos, end - pos), a, s, t);
    pos = end + 1;
    const uint64_t target = t ? t : stopThread;

    if (!valid || all ||
        std::find(matched.begin(), matched.end(), target) != matched.end()) {
      continue;
    }

    matched.push_back(target);
    all = !t;

    if (steps)
      continue;

    if (a == 's' || a == 'S') {
      act = a;
      thread = t;
      sig = s;
      steps = true;
    } else if (a == 'C' && target == stopThread) {
      act = 'C';
      sig = s;
    }
  }

  const bool resume = valid && resumeAction(act, sig, thread, 0, false);

  if (!resume)
    connection.send("E01");

  return resume;
}

void GdbStub::sendHostInfo(bool proc) {
  const ArchInfo &ai = m.arch();
  lldb = true;
  const char *os = ai.x86 ? "macosx"
                   : ai.kind == ARCH_ARM64_32 ||
                           (m.programInfo().cpuSubtype & 0xffffff) == ARM_V7K
                       ? "watchos"
                       : "ios";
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

  connection.send(r);
}

void GdbStub::sendLibraryInfos(const std::string &a) {
  if (a.empty()) { // does the stub have it
    connection.send("OK");
    return;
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

  connection.send(imagesJson(only));
}

bool GdbStub::query(const std::string &p) {
  if (startsWith(p, "qSupported")) {
    swbreak = p.find("swbreak+") != std::string::npos;
    connection.send(
        "PacketSize=4000;qXfer:features:read+;qXfer:libraries:read+;"
        "QStartNoAckMode+;swbreak+;hwbreak+;"
        "vContSupported+");
    return true;
  }

  if (p == "QStartNoAckMode") {
    connection.send("OK");
    connection.stopAcks();
    return true;
  }

  if (p == "QListThreadsInStopReply") {
    threadList = true;
    connection.send("OK");
    return true;
  }

  if (p == "qHostInfo" || p == "qProcessInfo") {
    sendHostInfo(p == "qProcessInfo");
    return true;
  }

  if (startsWith(p, "jGetLoadedDynamicLibrariesInfos:")) {
    sendLibraryInfos(p.substr(strlen("jGetLoadedDynamicLibrariesInfos:")));
    return true;
  }

  if (p == "qC") {
    connection.send(fmt("QC%llx", (unsigned long long)stopThread));
    return true;
  }

  if (p == "qfThreadInfo") {
    std::string r = "m";

    for (uint64_t id : m.scheduler().threadIds())
      r += fmt(r.size() > 1 ? ",%llx" : "%llx", (unsigned long long)id);

    connection.send(r);
    return true;
  }

  if (p == "qsThreadInfo") {
    connection.send("l");
    return true;
  }

  if (startsWith(p, "qThreadStopInfo")) {
    uint64_t t = 0;
    connection.send(threadArg(p.substr(15), t) ? stopReply(t ? t : stopThread)
                                               : "E01");
    return true;
  }

  if (p == "qAttached") {
    connection.send("1");
    return true;
  }

  if (startsWith(p, "qSymbol")) {
    connection.send("OK");
    return true;
  }

  if (startsWith(p, "qXfer:features:read:target.xml:")) {
    connection.send(
        xfer(targetXml(), p.substr(strlen("qXfer:features:read:target.xml:"))));
    return true;
  }

  if (startsWith(p, "qXfer:libraries:read::")) {
    imagesSeen = imagesSignature();
    connection.send(
        xfer(librariesXml(), p.substr(strlen("qXfer:libraries:read::"))));
    return true;
  }

  return false;
}

bool GdbStub::handle(const std::string &p, bool &resume) {
  if (p.empty())
    return false;

  std::string arg = p.substr(1);

  switch (p[0]) {
  case '?':
    connection.send(stopReply(stopThread));
    return true;

  case 'H':
    setThread(p);
    return true;

  case 'T':
    threadAlive(arg);
    return true;

  case 'g':
    connection.send(readRegs(regThread));
    return true;

  case 'G':
    connection.send(writeRegs(regThread, arg) ? "OK" : "E01");
    return true;

  case 'p':
    readRegister(arg);
    return true;

  case 'P':
    writeRegister(arg);
    return true;

  case 'm':
    readMemory(arg);
    return true;

  case 'M':
    writeMemory(arg);
    return true;

  case 'Z':
  case 'z':
    return changeBreakpoint(p);

  case 'c':
  case 's':
  case 'C':
  case 'S':
    resume = continuePacket(p[0], arg);
    return true;

  case 'k':
    killProgram();

  case 'D':
    detach();
    resume = true;
    return true;

  default:
    break;
  }

  if (p == "vCont?") {
    connection.send("vCont;c;C;s;S");
    return true;
  }

  if (startsWith(p, "vCont;")) {
    resume = resumeThreads(p);
    return true;
  }

  return query(p);
}
