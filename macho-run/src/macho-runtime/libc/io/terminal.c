/* Copyright (C) 2026 by Thomas Poechtrager
   SPDX-License-Identifier: MIT */

/* Terminals: a descriptor is a terminal when the loader says that the host descriptor is one
   (src/loader/syscalls/system/terminals.cpp). The attributes can be read and set; those of the terminal of
   the user are restored when the outermost macho-run ends (src/loader/support/terminal-settings.h). */
#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <string.h>
#include <sys/ioctl.h>
#include <mrunnet.h>
#include <mrun-extras.h>
#include <stdlib.h>
#include <termios.h>
#include <unistd.h>
#include <mrun-old-sdk.h>

extern long mrun_terminal_info(long fd); /* -1 or rows << 16 | columns */

/* A descriptor that is not open gives EBADF where macOS says so; an open one that is no terminal gives ENOTTY. */
static int not_open(int fd) {
  return fcntl(fd, F_GETFD) < 0;
}

int isatty(int fd) {
  if (mrun_terminal_info(fd) >= 0)
    return 1;

  errno = not_open(fd) ? EBADF : ENOTTY;
  return 0;
}

static int get_winsize(int fd, struct winsize* ws) {
  long info = mrun_terminal_info(fd);

  if (info < 0) {
    errno = not_open(fd) ? EBADF : ENOTTY;
    return -1;
  }

  memset(ws, 0, sizeof *ws);
  ws->ws_row = (unsigned short)(info >> 16);
  ws->ws_col = (unsigned short)(info & 0xffff);
  return 0;
}

/* The attributes and calls of a terminal: the user's or a pseudo terminal of the program. */
static long term_call(int op, uint64_t a0, uint64_t a1, uint64_t a2) {
  uint64_t block[8] = {a0, a1, a2, 0, 0, 0, 0, 0};
  long r;

  do { /* a handler with SA_RESTART interrupted the call */
    r = mrun_extras(op, block);
  } while (r == -MRUN_NET_RETRY);

  if (r < 0) {
    errno = r == -ENOTTY && not_open((int)a0) ? EBADF : (int)-r;
    return -1;
  }

  return r;
}

int tcgetattr(int fd, struct termios* t) {
  struct mrun_termios e;

  if (term_call(EXTRAS_TERM_GET, (uint64_t)(int64_t)fd, (uint64_t)(uintptr_t)&e, 0) < 0)
    return -1;

  t->c_iflag = (tcflag_t)e.iflag;
  t->c_oflag = (tcflag_t)e.oflag;
  t->c_cflag = (tcflag_t)e.cflag;
  t->c_lflag = (tcflag_t)e.lflag;
  memcpy(t->c_cc, e.cc, sizeof t->c_cc);
  t->c_ispeed = (speed_t)e.ispeed;
  t->c_ospeed = (speed_t)e.ospeed;
  return 0;
}

int tcsetattr(int fd, int actions, const struct termios* t) {
  struct mrun_termios e;

  actions &= ~TCSASOFT;

  if (actions != TCSANOW && actions != TCSADRAIN && actions != TCSAFLUSH) {
    errno = EINVAL;
    return -1;
  }

  memset(&e, 0, sizeof e);
  e.iflag = t->c_iflag;
  e.oflag = t->c_oflag;
  e.cflag = t->c_cflag;
  e.lflag = t->c_lflag;
  memcpy(e.cc, t->c_cc, sizeof e.cc);
  e.ispeed = t->c_ispeed;
  e.ospeed = t->c_ospeed;
  return (int)term_call(EXTRAS_TERM_SET, (uint64_t)(int64_t)fd, (uint64_t)actions, (uint64_t)(uintptr_t)&e);
}

int tcflush(int fd, int queue) {
  return (int)term_call(EXTRAS_TERM_CTL, (uint64_t)(int64_t)fd, EXTRAS_TC_FLUSH, (uint64_t)queue);
}

int tcdrain(int fd) {
  return (int)term_call(EXTRAS_TERM_CTL, (uint64_t)(int64_t)fd, EXTRAS_TC_DRAIN, 0);
}

int tcflow(int fd, int action) {
  return (int)term_call(EXTRAS_TERM_CTL, (uint64_t)(int64_t)fd, EXTRAS_TC_FLOW, (uint64_t)action);
}

int tcsendbreak(int fd, int duration) {
  return (int)term_call(EXTRAS_TERM_CTL, (uint64_t)(int64_t)fd, EXTRAS_TC_BREAK, (uint64_t)duration);
}

pid_t tcgetpgrp(int fd) {
  return (pid_t)term_call(EXTRAS_PGRP_GET, (uint64_t)(int64_t)fd, 0, 0);
}

int tcsetpgrp(int fd, pid_t pgrp) {
  return (int)term_call(EXTRAS_PGRP_SET, (uint64_t)(int64_t)fd, (uint64_t)pgrp, 0);
}

speed_t cfgetispeed(const struct termios* t) {
  return t->c_ispeed;
}

speed_t cfgetospeed(const struct termios* t) {
  return t->c_ospeed;
}

int cfsetispeed(struct termios* t, speed_t speed) {
  t->c_ispeed = speed;
  return 0;
}

int cfsetospeed(struct termios* t, speed_t speed) {
  t->c_ospeed = speed;
  return 0;
}

int cfsetspeed(struct termios* t, speed_t speed) {
  t->c_ispeed = t->c_ospeed = speed;
  return 0;
}

void cfmakeraw(struct termios* t) {
  t->c_iflag &= ~(IMAXBEL | IXOFF | INPCK | BRKINT | PARMRK | ISTRIP | INLCR | IGNCR | ICRNL | IXON | IGNPAR);
  t->c_iflag |= IGNBRK;
  t->c_oflag &= ~OPOST;
  t->c_lflag &= ~(ECHO | ECHOE | ECHOK | ECHONL | ICANON | ISIG | IEXTEN | NOFLSH | TOSTOP | PENDIN);
  t->c_cflag &= ~(CSIZE | PARENB);
  t->c_cflag |= CS8 | CREAD;
  t->c_cc[VMIN] = 1;
  t->c_cc[VTIME] = 0;
}

/* The window size, FIONBIO, FIONREAD, SIOCATMARK, FIOCLEX and FIONCLEX, and the attributes and the setup of a pseudo terminal. */
int ioctl(int fd, unsigned long req, ...) {
  va_list ap;
  void* arg;

  va_start(ap, req);
  arg = va_arg(ap, void*);
  va_end(ap);

  if (req == TIOCGWINSZ) {
    if (get_winsize(fd, (struct winsize*)arg) == 0)
      return 0;
    return -1;
  }

  if (req == TIOCGETA)
    return tcgetattr(fd, (struct termios*)arg);
  if (req == TIOCSETA)
    return tcsetattr(fd, TCSANOW, (const struct termios*)arg);
  if (req == TIOCSETAW)
    return tcsetattr(fd, TCSADRAIN, (const struct termios*)arg);
  if (req == TIOCSETAF)
    return tcsetattr(fd, TCSAFLUSH, (const struct termios*)arg);

  if (req == TIOCSWINSZ) {
    const struct winsize* ws = arg;

    return (int)term_call(EXTRAS_WINSIZE_SET, (uint64_t)(int64_t)fd, ws->ws_row, ws->ws_col);
  }

  if (req == TIOCPTYGRANT)
    return grantpt(fd);
  if (req == TIOCPTYUNLK)
    return unlockpt(fd);
  if (req == TIOCPTYGNAME)
    return ptsname_r(fd, (char*)arg, 128);

  if (req == FIONBIO || req == FIONREAD || req == SIOCATMARK) {
    uint64_t a[8] = {(uint64_t)fd, req == FIONBIO ? 0 : req == FIONREAD ? 1 : 2, (uint64_t)(uintptr_t)arg};
    long r = mrun_net_call(NET_IOCTL, a);

    if (r < 0) {
      errno = (int)-r;
      return -1;
    }

    return 0;
  }

  if (req == FIOCLEX || req == FIONCLEX)
    return fcntl(fd, F_SETFD, req == FIOCLEX ? FD_CLOEXEC : 0);

  errno = ENOTTY;
  return -1;
}

int sockatmark(int fd) {
  int at;

  return ioctl(fd, SIOCATMARK, &at) < 0 ? -1 : at != 0;
}
