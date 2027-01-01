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

// Saving and restoring the settings of the user's terminal, see
// terminal-settings.h.
//
// The outermost run binds a datagram socket with the abstract name
// "macho-run-tty.<pid>". Another run finds it by that name among its ancestors,
// so host programs in between (a shell, env -i) do not hide it, and sends it
// the settings before its first change.
#include "support/terminal-settings.h"
#include <csignal>

#ifndef __linux__
namespace terminal {
void start(bool, int, bool) {}
void setHelper(pid_t) {}
void forked() {}
void willChange(int) {}
void restore() {}
void suspend() {}
void resume() {}
void (*defaultHandler(int))(int) { return SIG_DFL; }
int prepareExec() { return -1; }
void execFailed() {}
} // namespace terminal
#else

#include "support/own-descriptors.h"
#include <atomic>
#include <cerrno>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fcntl.h>
#include <mutex>
#include <pthread.h>
#include <set>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <sys/un.h>
#include <termios.h>
#include <unistd.h>

namespace terminal {
namespace {

// A terminal of the user. 'original': its settings before the first change,
// valid when 'saved'. 'claimed': one caller of save() writes them.
struct Terminal {
  dev_t dev;
  char path[64];
  std::atomic<bool> claimed;
  std::atomic<bool> saved;
  termios original;
  bool suspended; // resume() puts STOPPED back
  termios stopped;
  // continued in the background: the shell has the terminal, with the original
  // settings or its own
  bool handedBack;
};

// A datagram to the outermost run: the settings of a terminal before a change,
// or (from itself over an execve) a terminal of the user that has none yet.
struct Message {
  dev_t dev;
  bool saved;
  char path[64];
  termios original;
};

// three standard descriptors and the controlling terminal
const int MaxTerminals = 4;
Terminal terminals[MaxTerminals];
std::atomic<int> count(0);
bool outermost = false;
int sock = -1;   // of the outermost run
pid_t owner = 0; // the outermost run above this one, once known
// terminals that the outermost run has been told about
std::set<dev_t> reported;
std::mutex mutex;
bool nativeMode = false;
std::atomic<pid_t> helper(0);

const int FatalSignals[] = {SIGHUP,  SIGINT,    SIGQUIT, SIGTERM,
                            SIGUSR1, SIGUSR2,   SIGALRM, SIGXCPU,
                            SIGXFSZ, SIGVTALRM, SIGPROF};
const int StopSignals[] = {SIGTSTP, SIGTTIN, SIGTTOU};

// threads that are taking and saving settings
std::atomic<int> saving(0);

// A message is gone from the socket once it is received. Until its settings are
// saved, the signals whose handlers call restore() or suspend() wait in this
// thread, and the handlers of other threads wait in awaitSaved().
class SaveSection {
public:
  SaveSection() {
    sigset_t held;
    sigemptyset(&held);

    for (int hs : FatalSignals)
      sigaddset(&held, hs);

    for (int hs : StopSignals)
      sigaddset(&held, hs);

    pthread_sigmask(SIG_BLOCK, &held, &old);
    saving++;
  }

  ~SaveSection() {
    saving--;
    pthread_sigmask(SIG_SETMASK, &old, nullptr);
  }

private:
  sigset_t old;
};

// Async-signal-safe: nanosleep. Bounded, for a fault inside a SaveSection.
void awaitSaved() {
  const timespec pause = {0, 1000000};

  for (int i = 0; i < 1000 && saving; i++)
    nanosleep(&pause, nullptr);
}

// The controlling terminal of this process, 0 without one. Async-signal-safe.
dev_t controllingTerminal() {
  int fd = open("/proc/self/stat", O_RDONLY | O_CLOEXEC);

  if (fd < 0)
    return 0;

  char buf[512];
  ssize_t n = read(fd, buf, sizeof buf - 1);
  close(fd);

  if (n <= 0)
    return 0;

  buf[n] = 0;
  // the name of the program may hold anything
  const char *p = strrchr(buf, ')');

  // state, ppid, pgrp, session, tty_nr
  for (int field = 0; p && field < 5; field++)
    p = strchr(p + 1, ' ');

  unsigned long nr = 0;

  // not strtoul: signal handlers come here
  while (p && *++p >= '0' && *p <= '9')
    nr = nr * 10 + (unsigned long)(*p - '0');

  return nr ? makedev((nr >> 8) & 0xfff, (nr & 0xff) | ((nr >> 12) & 0xfff00))
            : 0;
}

// The device of the terminal FD, 0 when it is none. A descriptor of /dev/tty
// stands for the controlling terminal.
dev_t deviceOf(int fd) {
  struct stat st;
  termios settings; // not isatty: signal handlers come here

  if (tcgetattr(fd, &settings) != 0 || fstat(fd, &st) != 0)
    return 0;

  return st.st_rdev == makedev(5, 0) ? controllingTerminal() : st.st_rdev;
}

socklen_t socketName(pid_t pid, sockaddr_un &a) {
  memset(&a, 0, sizeof a);
  a.sun_family = AF_UNIX;
  int n = snprintf(a.sun_path + 1, sizeof a.sun_path - 1, "macho-run-tty.%ld",
                   (long)pid);
  return (socklen_t)(offsetof(sockaddr_un, sun_path) + 1 + n);
}

pid_t parentOf(pid_t pid) {
  char path[64], buf[512];
  snprintf(path, sizeof path, "/proc/%ld/stat", (long)pid);
  int fd = open(path, O_RDONLY | O_CLOEXEC);

  if (fd < 0)
    return 0;

  ssize_t n = read(fd, buf, sizeof buf - 1);
  close(fd);

  if (n <= 0)
    return 0;

  buf[n] = 0;
  const char *p = strrchr(buf, ')');
  return p && strlen(p) > 4 ? (pid_t)strtol(p + 4, nullptr, 10) : 0;
}

// The outermost run among the ancestors of this process, or 0.
pid_t findOwner() {
  LoaderFdLimit raised;
  int s = socket(AF_UNIX, SOCK_DGRAM | SOCK_CLOEXEC, 0);

  if (s < 0)
    return 0;

  pid_t pid = getppid(), found = 0;

  for (int depth = 0; pid > 1 && depth < 64; depth++, pid = parentOf(pid)) {
    sockaddr_un a;
    socklen_t len = socketName(pid, a);

    if (connect(s, (sockaddr *)&a, len) == 0) {
      found = pid;
      break;
    }
  }

  close(s);
  return found;
}

Terminal *lookup(dev_t dev) {
  for (int i = 0; i < count; i++)
    if (terminals[i].dev == dev)
      return &terminals[i];

  return nullptr;
}

void addTerminal(dev_t dev, const char *path) {
  if (!dev || lookup(dev) || count >= MaxTerminals)
    return;

  Terminal &t = terminals[count];
  t.dev = dev;
  // not snprintf: signal handlers come here
  const size_t length = strnlen(path, sizeof t.path - 1);
  memcpy(t.path, path, length);
  t.path[length] = 0;
  count++;
}

// Keeps 'original' for the terminal 'dev'.
// The first settings that come for a terminal are the ones from before any
// change. The signal handlers come here without 'mutex', also in the middle of
// another save.
void save(dev_t dev, const termios &original) {
  Terminal *t = lookup(dev);

  if (t && !t->claimed.exchange(true)) {
    t->original = original;
    t->saved = true;
  }
}

// Takes what other runs have sent. Async-signal-safe.
void drain() {
  if (sock < 0)
    return;

  SaveSection section;

  for (;;) {
    Message m;
    iovec io = {&m, sizeof m};
    union {
      char buf[CMSG_SPACE(sizeof(ucred))];
      cmsghdr align;
    } control;
    msghdr h;
    memset(&h, 0, sizeof h);
    h.msg_iov = &io;
    h.msg_iovlen = 1;
    h.msg_control = control.buf;
    h.msg_controllen = sizeof control.buf;

    ssize_t n = recvmsg(sock, &h, MSG_DONTWAIT);

    if (n < 0)
      return;

    // Anyone can send to an abstract socket: take messages of this user and of
    // root only.
    cmsghdr *c = CMSG_FIRSTHDR(&h);

    if (n != (ssize_t)sizeof m || !c || c->cmsg_level != SOL_SOCKET ||
        c->cmsg_type != SCM_CREDENTIALS) {
      continue;
    }

    ucred cred;
    memcpy(&cred, CMSG_DATA(c), sizeof cred);

    if (cred.uid != getuid() && cred.uid != 0)
      continue;

    m.path[sizeof m.path - 1] = 0;

    if (cred.pid == getpid())
      addTerminal(m.dev, m.path);

    if (m.saved)
      save(m.dev, m.original);
  }
}

// Sends 'm' to the outermost run 'pid'; a lost message is not repeated.
void send(pid_t pid, const Message &m) {
  LoaderFdLimit raised;
  int s = socket(AF_UNIX, SOCK_DGRAM | SOCK_CLOEXEC, 0);

  if (s < 0)
    return;

  sockaddr_un a;
  socklen_t len = socketName(pid, a);
  // A full queue already holds earlier settings.
  ssize_t n =
      sendto(s, &m, sizeof m, MSG_DONTWAIT | MSG_NOSIGNAL, (sockaddr *)&a, len);
  (void)n;
  close(s);
}

// A descriptor of the terminal T: a standard one, else opened here (*OPENED).
// -1 when it is gone.
int openTerminal(const Terminal &t, bool *opened) {
  *opened = false;

  for (int fd = 0; fd <= 2; fd++)
    if (deviceOf(fd) == t.dev)
      return fd;

  const char *paths[] = {t.path, "/dev/tty"};

  for (const char *path : paths) {
    int fd =
        *path ? open(path, O_RDWR | O_NOCTTY | O_NONBLOCK | O_CLOEXEC) : -1;

    if (fd >= 0 && deviceOf(fd) == t.dev) {
      *opened = true;
      return fd;
    }

    if (fd >= 0)
      close(fd);
  }

  return -1;
}

// tcsetattr also from a background process group, which would stop by SIGTTOU
// otherwise.
void setFromAnywhere(int fd, const termios &t) {
  sigset_t block, old;
  sigemptyset(&block);
  sigaddset(&block, SIGTTOU);
  pthread_sigmask(SIG_BLOCK, &block, &old);

  while (tcsetattr(fd, TCSANOW, &t) != 0 && errno == EINTR) {
  }

  pthread_sigmask(SIG_SETMASK, &old, nullptr);
}

bool foreground(int fd) {
  pid_t group = tcgetpgrp(fd);
  // not the controlling terminal: no job control
  return group < 0 || group == getpgrp();
}

// Async-signal-safe: restore, signal, pthread_sigmask and raise.
void onFatal(int hs) {
  restore();
  signal(hs, SIG_DFL);
  sigset_t s;
  sigemptyset(&s);
  sigaddset(&s, hs);
  pthread_sigmask(SIG_UNBLOCK, &s, nullptr);
  raise(hs);
}

void install(int hs, void (*handler)(int)) {
  struct sigaction sa;
  memset(&sa, 0, sizeof sa);
  sigfillset(&sa.sa_mask);
  sa.sa_flags = SA_RESTART;
  sa.sa_handler = handler;
  sigaction(hs, &sa, nullptr);
}

// Async-signal-safe: suspend, resume, install, signal, pthread_sigmask, kill,
// raise and errno.
void onStop(int hs) {
  int e = errno;
  suspend();
  signal(hs, SIG_DFL);
  sigset_t s;
  sigemptyset(&s);
  sigaddset(&s, hs);
  pthread_sigmask(SIG_UNBLOCK, &s, nullptr);
  pid_t pid = helper;

  if (pid > 0)
    kill(pid, SIGSTOP);

  // stops here; in an orphaned process group the kernel drops the signal
  raise(hs);

  if (pid > 0)
    kill(pid, SIGCONT);

  pthread_sigmask(SIG_BLOCK, &s, nullptr);
  install(hs, onStop);
  resume();
  errno = e;
}

} // namespace

// The functions of terminal-settings.h.
void start(bool guestChild, int inheritedFd, bool native) {
  nativeMode = native;

  // The helper of --native ignores the stop signals: the loader takes them for
  // both, also in a nested run.
  for (int hs : StopSignals) {
    struct sigaction old;

    if (native && sigaction(hs, nullptr, &old) == 0 &&
        old.sa_handler == SIG_DFL) {
      install(hs, onStop);
    }
  }

  if (inheritedFd >= 0) { // the image before an execve was the outermost run
    sock = inheritedFd;
    fcntl(sock, F_SETFD, FD_CLOEXEC);
    outermost = true;
  } else if (!guestChild && !(owner = findOwner())) {
    outermost = true;
    LoaderFdLimit raised;
    sock = loaderFd(socket(AF_UNIX, SOCK_DGRAM | SOCK_CLOEXEC, 0));
    sockaddr_un a;
    socklen_t len = socketName(getpid(), a);
    int on = 1;

    if (sock >= 0 &&
        (setsockopt(sock, SOL_SOCKET, SO_PASSCRED, &on, sizeof on) != 0 ||
         bind(sock, (sockaddr *)&a, len) != 0)) {
      close(sock);
      sock = -1;
    }
  }

  if (!outermost)
    return;

  drain();

  if (inheritedFd < 0) {
    for (int fd = 0; fd <= 2; fd++) {
      char path[64];

      if (ttyname_r(fd, path, sizeof path) == 0)
        addTerminal(deviceOf(fd), path);
    }

    addTerminal(controllingTerminal(), "/dev/tty");
  }

  if (count == 0)
    return;

  // A signal that ends or stops the loader while the program has its default
  // action. The handlers that the program installs replace these;
  // Signals::setHostAction asks defaultHandler() when it goes back to the
  // default.
  for (int hs : FatalSignals) {
    struct sigaction old;

    if (sigaction(hs, nullptr, &old) == 0 && old.sa_handler == SIG_DFL)
      install(hs, onFatal);
  }

  for (int hs : StopSignals) {
    struct sigaction old;

    if (sigaction(hs, nullptr, &old) == 0 && old.sa_handler == SIG_DFL)
      install(hs, onStop);
  }
}

void setHelper(pid_t pid) { helper = pid; }

void forked() {
  if (outermost) {
    owner = getppid();
    outermost = false;
  }

  if (sock >= 0) {
    close(sock);
    sock = -1;
  }

  reported.clear();
  new (&mutex) std::mutex;
  saving = 0;
}

void willChange(int fd) {
  std::lock_guard<std::mutex> l(mutex);
  Message m;
  memset(&m, 0, sizeof m);
  m.dev = deviceOf(fd);
  m.saved = true;

  if (!m.dev || tcgetattr(fd, &m.original) != 0)
    return;

  if (outermost) {
    SaveSection section;
    drain(); // an earlier change of another run comes first
    save(m.dev, m.original);

    if (Terminal *t = lookup(m.dev))
      t->handedBack = false;
  } else if (!reported.count(m.dev)) {
    if (!owner)
      owner = findOwner();

    if (owner) {
      send(owner, m);
      reported.insert(m.dev);
    }
  }
}

void restore() {
  if (!outermost)
    return;

  int e = errno;
  drain();
  awaitSaved();

  for (int i = 0; i < count; i++) {
    const Terminal &t = terminals[i];
    bool opened;
    int fd = t.saved ? openTerminal(t, &opened) : -1;

    if (fd >= 0) {
      if (!t.handedBack || foreground(fd))
        setFromAnywhere(fd, t.original);

      if (opened)
        close(fd);
    }
  }

  errno = e;
}

void suspend() {
  if (!outermost)
    return;

  drain();
  awaitSaved();

  for (int i = 0; i < count; i++) {
    Terminal &t = terminals[i];
    bool opened;
    int fd = t.saved ? openTerminal(t, &opened) : -1;

    if (fd < 0)
      continue;

    // A stop by SIGTTOU or SIGTTIN comes in the background, where the settings
    // are those of another program.
    if (foreground(fd) && tcgetattr(fd, &t.stopped) == 0) {
      t.suspended = true;
      setFromAnywhere(fd, t.original);
    }

    if (opened)
      close(fd);
  }
}

void resume() {
  if (!outermost)
    return;

  for (int i = 0; i < count; i++) {
    Terminal &t = terminals[i];
    bool opened;
    int fd = t.suspended ? openTerminal(t, &opened) : -1;
    t.suspended = false;

    if (fd < 0)
      continue;

    // after bg the terminal belongs to the shell
    t.handedBack = !foreground(fd);

    if (!t.handedBack)
      setFromAnywhere(fd, t.stopped);

    if (opened)
      close(fd);
  }
}

void (*defaultHandler(int hs))(int) {
  const bool terminal = outermost && count > 0;

  for (int s : FatalSignals)
    if (s == hs && terminal)
      return onFatal;

  for (int s : StopSignals)
    if (s == hs && (terminal || nativeMode))
      return onStop;

  return SIG_DFL;
}

int prepareExec() {
  if (!outermost || sock < 0 || count == 0)
    return -1;

  drain();

  for (int i = 0; i < count; i++) {
    Message m;
    memset(&m, 0, sizeof m);
    m.dev = terminals[i].dev;
    m.saved = terminals[i].saved;
    memcpy(m.path, terminals[i].path, sizeof m.path);

    if (m.saved)
      m.original = terminals[i].original;

    send(getpid(), m);
  }

  fcntl(sock, F_SETFD, 0);
  return sock;
}

void execFailed() {
  if (outermost && sock >= 0) {
    fcntl(sock, F_SETFD, FD_CLOEXEC);
    drain();
  }
}

} // namespace terminal
#endif
