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

// Terminals and pseudo terminals of the host: Call::TERMINAL_INFO and the
// operations of Call::Extras (macho-runtime/include/mrun-extras.h).
#include "../../../macho-runtime/include/mrun-extras.h"
#include "core/machine.h"
#include "guest/darwin-errors.h"
#include "syscalls/files/descriptors.h"
#include "syscalls/system/terminals.h"
#include <sys/ioctl.h>
#include <unistd.h>
#ifdef __linux__
#include "support/terminal-settings.h"
#include "syscalls/blocking.h"
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <termios.h>
#endif

// Call::TERMINAL_INFO(fd): -1 when 'fd' is not a host descriptor of the program
// (standard input, output, error or a file that the program opened) or not a
// terminal. Else the window size of the host terminal, rows in the high 16 bits
// and columns in the low 16 bits. A terminal that does not report a size gets
// 24 rows and 80 columns.
int64_t Terminals::windowSize(uint64_t fd) {
  // 'fd' is unsigned here: also a negative number must be in the table
  if (fd > 2 && !descriptors.opened().count((int)fd))
    return -1;

  if (!isatty((int)fd))
    return -1;

  winsize ws;
  unsigned rows = 24, cols = 80;

  if (ioctl((int)fd, TIOCGWINSZ, &ws) == 0 && ws.ws_row && ws.ws_col) {
    rows = ws.ws_row;
    cols = ws.ws_col;
  }

  return (int64_t)(rows << 16 | cols);
}

#ifdef __linux__
namespace {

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

} // namespace

// A terminal of the program: one of its descriptors, standard ones too, that is
// a terminal of the host.
bool Terminals::guestTerminal(int fd) {
  return descriptors.mayBeUsed(fd) && isatty(fd);
}

// A pseudo terminal that the program opened.
bool Terminals::ownPty(int fd) {
  if (!descriptors.openedByProgram(fd))
    return false;

  char name[64];

  return ptsname_r(fd, name, sizeof name) == 0 ||
         (ttyname_r(fd, name, sizeof name) == 0 &&
          !strncmp(name, "/dev/pts/", 9));
}

int64_t Terminals::serve(uint64_t op, const uint64_t *a) {
  switch (op) {
  case EXTRAS_PTY_GRANT:
  case EXTRAS_PTY_UNLOCK:
  case EXTRAS_PTY_NAME:
    return pseudoTerminal(op, a);

  case EXTRAS_TERM_GET:
    return getSettings(a);

  case EXTRAS_TERM_SET:
    return setSettings(a);

  case EXTRAS_WINSIZE_SET:
    return setWindowSize(a);

  case EXTRAS_TERM_CTTY:
    return setControlling(a);

  case EXTRAS_PGRP_GET:
    return foregroundGroup(a);

  case EXTRAS_PGRP_SET:
    return setForegroundGroup(a);

  case EXTRAS_TERM_CTL:
    return control(a);

  default:
    return -darwin::NOT_SUPPORTED;
  }
}

int64_t Terminals::pseudoTerminal(uint64_t op, const uint64_t *a) {
  Memory &m = machine.mem();
  int fd = (int)(int64_t)a[0];

  if (!descriptors.openedByProgram(fd))
    return -darwin::BAD_DESCRIPTOR;

  char probe[64];

  // not the master of a pseudo terminal
  if (ptsname_r(fd, probe, sizeof probe) != 0)
    return -darwin::NOT_TERMINAL;

  if (op == EXTRAS_PTY_GRANT)
    return grantpt(fd) < 0 ? -fileError(errno) : 0;

  if (op == EXTRAS_PTY_UNLOCK)
    return unlockpt(fd) < 0 ? -fileError(errno) : 0;

  char buf[128];

  if (ptsname_r(fd, buf, sizeof buf) != 0)
    return -darwin::NOT_TERMINAL;

  size_t n = strlen(buf) + 1;

  return n <= a[2] && m.store(a[1], buf, n) ? 0 : -darwin::OUT_OF_RANGE;
}

int64_t Terminals::getSettings(const uint64_t *a) {
  Memory &m = machine.mem();
  int fd = (int)(int64_t)a[0];
  termios t;
  mrun_termios d;

  if (!guestTerminal(fd))
    return -darwin::NOT_TERMINAL;

  if (tcgetattr(fd, &t) < 0)
    return -fileError(errno);

  termiosToDarwin(t, d);
  return m.store(a[1], &d, sizeof d) ? 0 : -darwin::BAD_ADDRESS;
}

int64_t Terminals::setSettings(const uint64_t *a) {
  Memory &m = machine.mem();
  int fd = (int)(int64_t)a[0], res = 0;
  termios t;
  mrun_termios d;
  int64_t g = 0;

  if (!guestTerminal(fd))
    return -darwin::NOT_TERMINAL;

  if (a[1] > 2 || !m.read(a[2], &d, sizeof d))
    return a[1] > 2 ? -darwin::INVALID_ARGUMENT : -darwin::BAD_ADDRESS;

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

  return g ? g : res < 0 ? -fileError(errno) : 0;
}

int64_t Terminals::setWindowSize(const uint64_t *a) {
  int fd = (int)(int64_t)a[0];
  winsize ws;

  memset(&ws, 0, sizeof ws);
  ws.ws_row = (unsigned short)a[1];
  ws.ws_col = (unsigned short)a[2];

  if (!ownPty(fd))
    return -darwin::NOT_TERMINAL;

  return ioctl(fd, TIOCSWINSZ, &ws) < 0 ? -fileError(errno) : 0;
}

int64_t Terminals::setControlling(const uint64_t *a) {
  int fd = (int)(int64_t)a[0];

  if (!descriptors.openedByProgram(fd))
    return -darwin::BAD_DESCRIPTOR;

  return ioctl(fd, TIOCSCTTY, 0) < 0 ? -fileError(errno) : 0;
}

int64_t Terminals::foregroundGroup(const uint64_t *a) {
  pid_t pg = tcgetpgrp((int)(int64_t)a[0]);

  return pg < 0 ? -(errno == ENOTTY &&
                            descriptors.belongsToLoader((int)(int64_t)a[0])
                        ? darwin::BAD_DESCRIPTOR
                        : fileError(errno))
                : pg;
}

int64_t Terminals::setForegroundGroup(const uint64_t *a) {
  int fd = (int)(int64_t)a[0], res = 0;

  if (!guestTerminal(fd))
    return -darwin::NOT_TERMINAL;

  if (int64_t g = blockingCall(machine, true, res,
                               [&] { return tcsetpgrp(fd, (pid_t)a[1]); }))
    return g;

  return res < 0 ? -fileError(errno) : 0;
}

int64_t Terminals::control(const uint64_t *a) {
  int fd = (int)(int64_t)a[0];
  int res = 0;

  if (!guestTerminal(fd))
    return -darwin::NOT_TERMINAL;

  auto act = [&] {
    switch (a[1]) {
    case EXTRAS_TC_FLUSH: // Darwin TCIFLUSH, TCOFLUSH, TCIOFLUSH are 1, 2, 3
      return a[2] >= 1 && a[2] <= 3 ? tcflush(fd, (int)a[2] == 1   ? TCIFLUSH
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

  if (int64_t g = blockingCall(machine, true, res, act))
    return g;

  return res < 0 ? -fileError(errno) : 0;
}
#endif
