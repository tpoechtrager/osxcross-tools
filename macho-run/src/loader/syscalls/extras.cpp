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

// Call::Extras: extended attributes and pseudo terminals of the host for the C
// library (macho-runtime/include/mrun-extras.h). A negative result is -errno of
// Darwin.
#include "../../macho-runtime/include/mrun-extras.h"
#include "core/machine.h"
#include "support/terminal-settings.h"
#include "syscalls/blocking.h"
#include "syscalls/syscalls.h"
#include <cstdlib>
#include <cstring>
#include "core/options.h"
#include "guest/darwin-errors.h"
#include <string>
#include <vector>
#include <sys/types.h>
#include <unistd.h>
#ifdef __linux__
#include <fcntl.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/xattr.h>
#include <termios.h>
#endif

namespace {

#ifdef __linux__

constexpr uint64_t XattrNoFollow = 1, XattrCreate = 2, XattrReplace = 4;

int64_t fail() {
  if (errno == ENODATA)
    return -darwin::NO_ATTRIBUTE;

  return -fileError(errno);
}

// The names of the program live in the "user." namespace of the host, whatever
// they are.
const char *const UserPrefix = "user.";

int64_t doGet(const std::string &path, int fd, const std::string &name,
              void *buf, size_t size, bool nofollow) {
  std::string n = UserPrefix + name;
  ssize_t r = fd >= 0    ? fgetxattr(fd, n.c_str(), buf, size)
              : nofollow ? lgetxattr(path.c_str(), n.c_str(), buf, size)
                         : getxattr(path.c_str(), n.c_str(), buf, size);
  return r < 0 ? fail() : r;
}

int64_t doSet(const std::string &path, int fd, const std::string &name,
              const void *buf, size_t size, uint64_t flags) {
  std::string n = UserPrefix + name;
  int hostFlags = flags & XattrCreate    ? XATTR_CREATE
                  : flags & XattrReplace ? XATTR_REPLACE
                                         : 0;
  int r = fd >= 0 ? fsetxattr(fd, n.c_str(), buf, size, hostFlags)
          : flags & XattrNoFollow
              ? lsetxattr(path.c_str(), n.c_str(), buf, size, hostFlags)
              : setxattr(path.c_str(), n.c_str(), buf, size, hostFlags);
  return r < 0 ? fail() : 0;
}

int64_t doRemove(const std::string &path, int fd, const std::string &name,
                 bool nofollow) {
  std::string n = UserPrefix + name;
  int r = fd >= 0    ? fremovexattr(fd, n.c_str())
          : nofollow ? lremovexattr(path.c_str(), n.c_str())
                     : removexattr(path.c_str(), n.c_str());
  return r < 0 ? fail() : 0;
}

// The names in the namespace "user." without the prefix, each with its NUL.
int64_t doList(const std::string &path, int fd, std::vector<char> &out,
               bool nofollow) {
  std::vector<char> all(65536);
  ssize_t r = fd >= 0    ? flistxattr(fd, all.data(), all.size())
              : nofollow ? llistxattr(path.c_str(), all.data(), all.size())
                         : listxattr(path.c_str(), all.data(), all.size());

  if (r < 0)
    return fail();

  const size_t prefix = strlen(UserPrefix);

  for (ssize_t i = 0; i < r;) {
    const char *name = all.data() + i;
    size_t len = strlen(name) + 1;

    if (!strncmp(name, UserPrefix, prefix) && len > prefix + 1)
      out.insert(out.end(), name + prefix, name + len);

    i += (ssize_t)len;
  }

  return 0;
}

// ---- terminals ----

// Darwin's flag bits (sys/termios.h) and the host's, as pairs (darwin, host). A
// table entry that is not a pair of single bits (the sizes of characters) is
// handled by hand.
struct FlagPair {
  uint64_t darwin;
  tcflag_t host;
};

const FlagPair InputFlags[] = {
    {0x1, IGNBRK},     {0x2, BRKINT},  {0x4, IGNPAR},  {0x8, PARMRK},
    {0x10, INPCK},     {0x20, ISTRIP}, {0x40, INLCR},  {0x80, IGNCR},
    {0x100, ICRNL},    {0x200, IXON},  {0x400, IXOFF}, {0x800, IXANY},
    {0x2000, IMAXBEL}, {0x4000, IUTF8}};
const FlagPair OutputFlags[] = {{0x1, OPOST},  {0x2, ONLCR},  {0x4, XTABS},
                                {0x10, OCRNL}, {0x20, ONOCR}, {0x40, ONLRET},
                                {0x80, OFILL}};
const FlagPair ControlFlags[] = {
    {0x400, CSTOPB}, {0x800, CREAD},   {0x1000, PARENB},  {0x2000, PARODD},
    {0x4000, HUPCL}, {0x8000, CLOCAL}, {0x10000, CRTSCTS}};
const FlagPair LocalFlags[] = {
    {0x1, ECHOKE},      {0x2, ECHOE},         {0x4, ECHOK},
    {0x8, ECHO},        {0x10, ECHONL},       {0x20, ECHOPRT},
    {0x40, ECHOCTL},    {0x80, ISIG},         {0x100, ICANON},
    {0x400, IEXTEN},    {0x800, EXTPROC},     {0x400000, TOSTOP},
    {0x800000, FLUSHO}, {0x20000000, PENDIN}, {0x80000000u, NOFLSH}};

template <size_t n> tcflag_t toHost(uint64_t v, const FlagPair (&table)[n]) {
  tcflag_t r = 0;

  for (const FlagPair &p : table)
    if (v & p.darwin)
      r |= p.host;

  return r;
}

template <size_t n> uint64_t toDarwin(tcflag_t v, const FlagPair (&table)[n]) {
  uint64_t r = 0;

  for (const FlagPair &p : table)
    if ((v & p.host) == p.host)
      r |= p.darwin;

  return r;
}

// Darwin: c_cc index, host: index.
const int CcMap[][2] = {
    {0, VEOF},    {1, VEOL},      {2, VEOL2},    {3, VERASE},
    {4, VWERASE}, {5, VKILL},     {6, VREPRINT}, {8, VINTR},
    {9, VQUIT},   {10, VSUSP},    {12, VSTART},  {13, VSTOP},
    {14, VLNEXT}, {15, VDISCARD}, {16, VMIN},    {17, VTIME}};

// Darwin's speed_t is the baud rate itself.
const struct {
  uint64_t baud;
  speed_t host;
} Speeds[] = {
    {0, B0},         {50, B50},         {75, B75},        {110, B110},
    {134, B134},     {150, B150},       {200, B200},      {300, B300},
    {600, B600},     {1200, B1200},     {1800, B1800},    {2400, B2400},
    {4800, B4800},   {9600, B9600},     {19200, B19200},  {38400, B38400},
    {57600, B57600}, {115200, B115200}, {230400, B230400}};

speed_t speedToHost(uint64_t baud) {
  for (const auto &s : Speeds)
    if (s.baud == baud)
      return s.host;

  return B38400;
}

uint64_t speedToDarwin(speed_t host) {
  for (const auto &s : Speeds)
    if (s.host == host)
      return s.baud;

  return 38400;
}

// The bits of the host that a table maps.
template <size_t n> tcflag_t mapped(const FlagPair (&table)[n]) {
  tcflag_t r = 0;

  for (const FlagPair &p : table)
    r |= p.host;

  return r;
}

// VMIN and VTIME are counts; the other control characters can be disabled, by
// 0xff on Darwin and 0 on Linux.
bool isCount(int hostIndex) { return hostIndex == VMIN || hostIndex == VTIME; }

// T holds the current settings: what Darwin's structure cannot express stays as
// it is.
void termiosToHost(const mrun_termios &d, termios &t) {
  t.c_iflag = (t.c_iflag & ~mapped(InputFlags)) | toHost(d.iflag, InputFlags);
  t.c_oflag = (t.c_oflag & ~mapped(OutputFlags)) | toHost(d.oflag, OutputFlags);
  t.c_cflag = (t.c_cflag & ~(mapped(ControlFlags) | CSIZE)) |
              toHost(d.cflag, ControlFlags);

  switch (d.cflag & 0x300) {
  case 0x000:
    t.c_cflag |= CS5;
    break;
  case 0x100:
    t.c_cflag |= CS6;
    break;
  case 0x200:
    t.c_cflag |= CS7;
    break;
  default:
    t.c_cflag |= CS8;
    break;
  }

  t.c_lflag = (t.c_lflag & ~mapped(LocalFlags)) | toHost(d.lflag, LocalFlags);

  for (const auto &m : CcMap) {
    t.c_cc[m[1]] =
        !isCount(m[1]) && d.cc[m[0]] == 0xff ? _POSIX_VDISABLE : d.cc[m[0]];
  }

  // A speed that Darwin's numbers do not have reads back as 38400: keep it
  // then.
  if (speedToDarwin(cfgetispeed(&t)) != d.ispeed)
    cfsetispeed(&t, speedToHost(d.ispeed));

  if (speedToDarwin(cfgetospeed(&t)) != d.ospeed)
    cfsetospeed(&t, speedToHost(d.ospeed));
}

void termiosToDarwin(const termios &t, mrun_termios &d) {
  memset(&d, 0, sizeof d);
  d.iflag = toDarwin(t.c_iflag, InputFlags);
  d.oflag = toDarwin(t.c_oflag, OutputFlags);
  d.cflag = toDarwin(t.c_cflag, ControlFlags);

  switch (t.c_cflag & CSIZE) {
  case CS5:
    break;
  case CS6:
    d.cflag |= 0x100;
    break;
  case CS7:
    d.cflag |= 0x200;
    break;
  default:
    d.cflag |= 0x300;
    break;
  }

  d.lflag = toDarwin(t.c_lflag, LocalFlags);

  for (const auto &m : CcMap) {
    d.cc[m[0]] =
        !isCount(m[1]) && t.c_cc[m[1]] == _POSIX_VDISABLE ? 0xff : t.c_cc[m[1]];
  }

  // the positions that Darwin has and Linux has not stay _POSIX_VDISABLE
  d.cc[7] = 0xff;
  d.cc[11] = 0xff;
  d.cc[18] = 0xff;
  d.cc[19] = 0xff;
  d.ispeed = speedToDarwin(cfgetispeed(&t));
  d.ospeed = speedToDarwin(cfgetospeed(&t));
}
#endif

} // namespace

// A terminal of the program: one of its descriptors, standard ones too, that is
// a terminal of the host.
bool Syscalls::guestTerminal(int fd) {
  return descriptors.mayBeUsed(fd) && isatty(fd);
}

// A pseudo terminal that the program opened.
bool Syscalls::ownPty(int fd) {
#ifdef __linux__
  if (!descriptors.openedByProgram(fd))
    return false;

  char name[64];

  return ptsname_r(fd, name, sizeof name) == 0 ||
         (ttyname_r(fd, name, sizeof name) == 0 &&
          !strncmp(name, "/dev/pts/", 9));
#else
  (void)fd;
  return false;
#endif
}

void Syscalls::sysExtras(uint64_t op, uint64_t block) {
  Memory &m = machine.mem();
  uint64_t a[8];

  if (!m.read(block, a, sizeof a)) {
    machine.setRet(-darwin::BAD_ADDRESS);
    return;
  }

#ifndef __linux__
  (void)op;
  machine.setRet(-darwin::NOT_SUPPORTED);
#else
  // Reads the guest's name: false when it is missing or too long for a name of
  // the host (ERANGE of Darwin).
  auto name = [&](uint64_t addr, std::string &out) {
    out = m.cstring(addr);
    return !out.empty() && out.size() < 128; // XATTR_MAXNAMELEN is 127
  };
  auto fdOf = [&](uint64_t v) { return (int)(int64_t)v; };
  auto checkFd = [&](int fd) { return !descriptors.belongsToLoader(fd); };
  std::string path, attr;
  int64_t r = -darwin::NOT_SUPPORTED;

  switch (op) {
  case EXTRAS_GETXATTR:
  case EXTRAS_SETXATTR:
  case EXTRAS_REMOVEXATTR:
  case EXTRAS_LISTXATTR: {
    int fd = fdOf(a[op == EXTRAS_REMOVEXATTR ? 3
                    : op == EXTRAS_LISTXATTR ? 4
                                             : 5]);

    if (fd >= 0 && !checkFd(fd)) {
      r = -darwin::BAD_DESCRIPTOR;
      break;
    }

    if (fd < 0 && (a[0] == 0 || (path = m.path(a[0])).empty())) {
      r = -darwin::BAD_ADDRESS;
      break;
    }

    if (op != EXTRAS_LISTXATTR) {
      if (!a[1] || !name(a[1], attr)) {
        r = attr.empty() ? -darwin::INVALID_ARGUMENT : -darwin::NAME_TOO_LONG;
        break;
      }
    }

    if (op == EXTRAS_GETXATTR) {
      size_t size = a[3];
      std::vector<char> buf(a[2] ? size : 0);
      bool nofollow = a[4] & XattrNoFollow;

      r = doGet(path, fd, attr, buf.empty() ? nullptr : buf.data(), buf.size(),
                nofollow);

      if (r > 0 && a[2] && !m.store(a[2], buf.data(), (size_t)r))
        r = -darwin::BAD_ADDRESS;
    } else if (op == EXTRAS_SETXATTR) {
      std::vector<char> buf(a[3]);

      if (a[3] && (!a[2] || !m.read(a[2], buf.data(), buf.size()))) {
        r = -darwin::BAD_ADDRESS;
        break;
      }

      r = doSet(path, fd, attr, buf.data(), buf.size(), a[4]);
    } else if (op == EXTRAS_REMOVEXATTR) {
      r = doRemove(path, fd, attr, a[2] & XattrNoFollow);
    } else {
      std::vector<char> names;

      r = doList(path, fd, names, a[3] & XattrNoFollow);

      if (r < 0)
        break;

      if (!a[1] || a[2] == 0) {
        r = (int64_t)names.size();
      } else if (names.size() > a[2]) {
        r = -darwin::OUT_OF_RANGE;
      } else {
        r = m.store(a[1], names.data(), names.size()) ? (int64_t)names.size()
                                                      : -darwin::BAD_ADDRESS;
      }
    }

    break;
  }

  case EXTRAS_PTY_GRANT:
  case EXTRAS_PTY_UNLOCK:
  case EXTRAS_PTY_NAME: {
    int fd = fdOf(a[0]);

    if (!descriptors.openedByProgram(fd)) {
      r = -darwin::BAD_DESCRIPTOR;
      break;
    }

    char probe[64];

    // not the master of a pseudo terminal
    if (ptsname_r(fd, probe, sizeof probe) != 0) {
      r = -darwin::NOT_TERMINAL;
      break;
    }

    if (op == EXTRAS_PTY_GRANT) {
      r = grantpt(fd) < 0 ? -fileError(errno) : 0;
    } else if (op == EXTRAS_PTY_UNLOCK) {
      r = unlockpt(fd) < 0 ? -fileError(errno) : 0;
    } else {
      char buf[128];

      if (ptsname_r(fd, buf, sizeof buf) != 0) {
        r = -darwin::NOT_TERMINAL;
      } else {
        size_t n = strlen(buf) + 1;

        r = n <= a[2] && m.store(a[1], buf, n) ? 0 : -darwin::OUT_OF_RANGE;
      }
    }

    break;
  }

  case EXTRAS_TERM_GET: {
    int fd = fdOf(a[0]);
    termios t;
    mrun_termios d;

    if (!guestTerminal(fd)) {
      r = -darwin::NOT_TERMINAL;
    } else if (tcgetattr(fd, &t) < 0) {
      r = -fileError(errno);
    } else {
      termiosToDarwin(t, d);
      r = m.store(a[1], &d, sizeof d) ? 0 : -darwin::BAD_ADDRESS;
    }

    break;
  }

  case EXTRAS_TERM_SET: {
    int fd = fdOf(a[0]), res = 0;
    termios t;
    mrun_termios d;
    int64_t g = 0;

    if (!guestTerminal(fd)) {
      r = -darwin::NOT_TERMINAL;
      break;
    }

    if (a[1] > 2 || !m.read(a[2], &d, sizeof d)) {
      r = a[1] > 2 ? -darwin::INVALID_ARGUMENT : -darwin::BAD_ADDRESS;
      break;
    }

    // In the background SIGTTOU stops the program or runs its handler. It has
    // to do so before the settings are read: until then they are those of the
    // program in the foreground. tcflow(TCOON) changes none of them.
    pid_t group = tcgetpgrp(fd);

    if (group >= 0 && group != getpgrp())
      g = blockingCall(machine, true, res, [&] { return tcflow(fd, TCOON); });

    if (!g && res >= 0 && (res = tcgetattr(fd, &t)) >= 0) {
      termiosToHost(d, t);
      terminal::willChange(fd);
      g = blockingCall(machine, true, res,
                       [&] { return tcsetattr(fd, (int)a[1], &t); });
    }

    r = g ? g : res < 0 ? -fileError(errno) : 0;
    break;
  }

  case EXTRAS_WINSIZE_SET: {
    int fd = fdOf(a[0]);
    winsize ws;

    memset(&ws, 0, sizeof ws);
    ws.ws_row = (unsigned short)a[1];
    ws.ws_col = (unsigned short)a[2];

    if (!ownPty(fd))
      r = -darwin::NOT_TERMINAL;
    else
      r = ioctl(fd, TIOCSWINSZ, &ws) < 0 ? -fileError(errno) : 0;

    break;
  }

  case EXTRAS_PROC_ARGS: {
    const Options &o = machine.options();
    char real[4096];
    std::string exe = realpath(o.program.c_str(), real) ? real : o.program;
    std::string data;
    int32_t argc = (int32_t)o.args.size() + 1;

    data.append((const char *)&argc, 4);
    data += exe;
    data.push_back(0);
    data += o.argv0.empty() ? o.program : o.argv0;
    data.push_back(0);

    for (const std::string &arg : o.args) {
      data += arg;
      data.push_back(0);
    }

    for (const std::string &var : o.env) {
      if (var.find('=') != std::string::npos) {
        data += var;
        data.push_back(0);
      }
    }

    r = (int64_t)data.size();

    if (a[0] && data.size() <= a[1] && !m.store(a[0], data.data(), data.size()))
      r = -darwin::BAD_ADDRESS;

    break;
  }

  case EXTRAS_TERM_CTTY: {
    int fd = fdOf(a[0]);

    if (!descriptors.openedByProgram(fd))
      r = -darwin::BAD_DESCRIPTOR;
    else
      r = ioctl(fd, TIOCSCTTY, 0) < 0 ? -fileError(errno) : 0;

    break;
  }

  case EXTRAS_PGRP_GET: {
    pid_t pg = tcgetpgrp(fdOf(a[0]));

    r = pg < 0 ? -(errno == ENOTTY && descriptors.belongsToLoader(fdOf(a[0]))
                       ? darwin::BAD_DESCRIPTOR
                       : fileError(errno))
               : pg;
    break;
  }

  case EXTRAS_PGRP_SET: {
    int fd = fdOf(a[0]), res = 0;

    if (!guestTerminal(fd)) {
      r = -darwin::NOT_TERMINAL;
    } else if (int64_t g = blockingCall(machine, true, res, [&] {
                 return tcsetpgrp(fd, (pid_t)a[1]);
               })) {
      r = g;
    } else {
      r = res < 0 ? -fileError(errno) : 0;
    }

    break;
  }

  case EXTRAS_PEERCRED: { // getpeereid: local sockets only, as on Darwin
    int fd = fdOf(a[0]), domain = 0;
    struct ucred cred;
    socklen_t len = sizeof domain, credLen = sizeof cred;

    if (!checkFd(fd)) {
      r = -darwin::BAD_DESCRIPTOR;
    } else if (getsockopt(fd, SOL_SOCKET, SO_DOMAIN, &domain, &len) ||
               (domain == AF_UNIX &&
                getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &cred, &credLen))) {
      r = -fileError(errno);
    } else if (domain != AF_UNIX) {
      r = -fileError(EINVAL);
    } else if (cred.uid == (uid_t)-1) {
      // Linux answers for a socket without a peer too
      r = -fileError(ENOTCONN);
    } else {
      uint32_t id[2] = {cred.uid, cred.gid};

      r = m.store(a[1], id, sizeof id) ? 0 : -darwin::BAD_ADDRESS;
    }

    break;
  }

  case EXTRAS_FORK_COPIES:
    r = 1; // a static program with an older runtime asks
    break;

  case EXTRAS_TERM_CTL: {
    int fd = fdOf(a[0]);
    int res = 0;

    if (!guestTerminal(fd)) {
      r = -darwin::NOT_TERMINAL;
      break;
    }

    auto control = [&] {
      switch (a[1]) {
      case EXTRAS_TC_FLUSH: // Darwin TCIFLUSH, TCOFLUSH, TCIOFLUSH are 1, 2, 3
        return a[2] >= 1 && a[2] <= 3
                   ? tcflush(fd, (int)a[2] == 1   ? TCIFLUSH
                                 : (int)a[2] == 2 ? TCOFLUSH
                                                  : TCIOFLUSH)
                   : (errno = EINVAL, -1);
      case EXTRAS_TC_DRAIN:
        return tcdrain(fd);
      case EXTRAS_TC_FLOW: // TCOOFF, TCOON, TCIOFF, TCION are 1 to 4
        return a[2] >= 1 && a[2] <= 4 ? tcflow(fd, (int)a[2] - 1)
                                      : (errno = EINVAL, -1);
      case EXTRAS_TC_BREAK:
        return tcsendbreak(fd, (int)a[2]);
      default:
        return (errno = EINVAL, -1);
      }
    };

    if (int64_t g = blockingCall(machine, true, res, control))
      r = g;
    else
      r = res < 0 ? -fileError(errno) : 0;

    break;
  }

  default:
    break;
  }

  machine.setRet(r);
#endif
}
