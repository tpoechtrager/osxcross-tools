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

// The helper process of a native program: its start, its failures and its end.

#ifdef __linux__
#include "../../../macho-runtime/include/mrun-interface.h"
#include "support/directories.h"
#include "support/interface.h"
#include "support/own-descriptors.h"
#include "support/process-times.h"
#include "native.h"
#include <cstddef>
#include <cstring>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <sys/socket.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <unistd.h>

namespace native {
const char *sigName(int sig) {
  switch (sig) {
  case SIGILL:
    return "SIGILL";
  case SIGSEGV:
    return "SIGSEGV";
  case SIGBUS:
    return "SIGBUS";
  case SIGFPE:
    return "SIGFPE";
  case SIGTRAP:
    return "SIGTRAP";
  case SIGABRT:
    return "SIGABRT";
  case SIGKILL:
    return "SIGKILL";
  case SIGTERM:
    return "SIGTERM";
  case SIGSYS:
    return "SIGSYS";
  default:
    return "a signal";
  }
}

// The helper names its process (and, by inheritance, its threads) after the
// program: htop and ps show it in the column of the command. The name has 15
// characters at most.
void NativeCpu::pushName() {
  const std::string &p = programArgv[0];
  std::string name =
      p.substr(p.rfind('/') == std::string::npos ? 0 : p.rfind('/') + 1)
          .substr(0, 15);
  uint64_t w[3] = {};

  memcpy(w, name.data(), name.size());
  ops.push_back({SET_NAME, w[0], w[1], w[2], -1, false, nullptr, false});
}

// The interface number of the helper PATH, -1 if it has none. helper.ld puts it
// at the start of the file.
static long long helperInterface(const std::string &path) {
  char head[4096];
  const int fd = open(path.c_str(), O_RDONLY | O_CLOEXEC);
  const ssize_t n = fd < 0 ? -1 : read(fd, head, sizeof head);

  if (fd >= 0)
    close(fd);

  for (ssize_t i = 0; i + (ssize_t)sizeof(struct mrun_interface) <= n; i++) {
    if (memcmp(head + i, MACHO_RUN_INTERFACE_TAG,
               sizeof MACHO_RUN_INTERFACE_TAG) == 0) {
      uint32_t number;
      memcpy(&number, head + i + offsetof(struct mrun_interface, number),
             sizeof number);
      return number;
    }
  }

  return -1;
}

// The child of launch: executes the helper PATH with SOCK as descriptor 3.
[[noreturn]] void NativeCpu::execHelper(const std::string &path, int sock) {
  if (sock != 3)
    dup2(sock, 3);
  else
    fcntl(3, F_SETFD, 0);

  // The helper does not use them. As a holder of the output pipes it would
  // delay the end of file for the reader until its own exit.
  int nul = open("/dev/null", O_RDWR);

  if (nul > 2) {
    dup2(nul, 0);
    dup2(nul, 1);
    dup2(nul, 2);
  }

  // old kernel: close what can be open
  if (syscall(SYS_close_range, 4, ~0u, 0) != 0)
    for (int fd = 4; fd < 1024; fd++)
      close(fd);

  // ps and htop show the program and its arguments, not the path of the
  // helper (which ignores its argv).
  std::vector<char *> gav;

  for (auto &a : programArgv)
    gav.push_back(const_cast<char *>(a.c_str()));

  gav.push_back(nullptr);
  execv(path.c_str(), gav.data());

  // too many or too long arguments: the helper does not need them
  if (errno == E2BIG) {
    char *av[] = {const_cast<char *>(path.c_str()), nullptr};
    execv(path.c_str(), av);
  }

  _exit(127);
}

void NativeCpu::launch() {
  std::string self(4096, 0);
  ssize_t n = readlink("/proc/self/exe", &self[0], self.size() - 1);

  if (n <= 0)
    throw Fail(EXIT_INTERNAL, "cannot find the path of the loader");

  self.resize(n);
  std::string path = machoRunDir + "/build/native-runner/" + helper;

  if (access(path.c_str(), X_OK) != 0) {
    throw Fail(EXIT_BAD_IMAGE,
               "cannot run " + path + " (build it with make native)");
  }

  checkInterface(path, helperInterface(path), "native helper", "make native");

  // the helper keeps this limit: it receives a descriptor for every mapping
  LoaderFdLimit raised;
  int sv[2];
  if (socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0, sv) != 0)
    throw Fail(EXIT_INTERNAL, "socketpair failed");

  sv[0] = loaderFd(sv[0]);
  sv[1] = loaderFd(sv[1]);

  fflush(stdout);
  fflush(stderr);
  const pid_t child = fork();

  if (child < 0) {
    close(sv[0]);
    close(sv[1]);
    throw Fail(EXIT_INTERNAL, "fork failed");
  }

  if (child == 0)
    execHelper(path, sv[1]);

  setHelper(child);
  close(sv[1]);
  mainChannel.sock = sv[0];
}

// The failure for a helper that the signal SIG has ended.
static Fail signalFailure(int sig) {
  int code = EXIT_INTERNAL, darwinSig = 0;

  switch (sig) {
  case SIGILL:
    code = EXIT_UNDEFINED;
    break;

  case SIGBUS:
    darwinSig = 10;
    // fall through
  case SIGSEGV:
    code = EXIT_READ_FAULT;
    break;

  case SIGFPE:
    darwinSig = 8;
    // fall through
  case SIGTRAP:
    code = EXIT_OTHER_EXCEPTION;
    break;
  }

  return Fail(code, std::string("program terminated by ") + sigName(sig),
              darwinSig);
}

// The failure for a helper that has exited with the status EX, -1 if none.
static Fail exitFailure(int ex) {
  // The helper reports setup failures before it can return a register block.
  enum HelperStatus {
    NO_NEW_PRIVILEGES_FAILED = 122,
    INSTALL_FILTER_FAILED = 123
  };

  if (ex == NO_NEW_PRIVILEGES_FAILED || ex == INSTALL_FILTER_FAILED) {
    return Fail(EXIT_INTERNAL, "the helper cannot install its seccomp filter "
                               "(the kernel needs CONFIG_SECCOMP_FILTER)");
  }

  const int noDescriptorLeft = 117;

  if (ex == noDescriptorLeft) {
    return Fail(EXIT_INTERNAL,
                "the hard limit for open files is too low (ulimit -Hn)");
  }

  enum PtrauthStatus {
    NO_PTRAUTH_INSTRUCTIONS = 118,
    PTRAUTH_KEYS_STUCK = 119
  };

  if (ex == NO_PTRAUTH_INSTRUCTIONS) {
    return Fail(EXIT_BAD_IMAGE, "this CPU lacks the pointer authentication "
                                "instructions of arm64e code (FEAT_PAuth, "
                                "ARMv8.3): use --unicorn");
  }

  if (ex == PTRAUTH_KEYS_STUCK) {
    return Fail(EXIT_BAD_IMAGE,
                "the kernel cannot switch pointer authentication off for "
                "arm64e code (Linux 5.13 "
                "or newer, or booted with arm64.nopauth): use --unicorn");
  }

  return Fail(EXIT_INTERNAL, fmt("the helper ended with status %d", ex));
}

Fail NativeCpu::helperFailure() {
  const bool forked = lifelineFd >= 0;
  killHelper();

  if (forked) // its parent is another helper
    return Fail(EXIT_INTERNAL, "the helper of the forked process ended");

  const int st = status;

  if (WIFSIGNALED(st))
    return signalFailure(WTERMSIG(st));

  return exitFailure(WIFEXITED(st) ? WEXITSTATUS(st) : -1);
}

[[noreturn]] void NativeCpu::helperEnded() { throw helperFailure(); }

void NativeCpu::takeHelperTimes(uint64_t &user, uint64_t &system) {
  user += lostUserUs;
  system += lostSystemUs;
  lostUserUs = lostSystemUs = 0;

  if (pid > 0)
    addProcessTimes(pid, user, system);
}

void NativeCpu::killHelper(bool wait) {
  printCounters();

  // The times of a helper that is reaped here go to this process and from there
  // to its parent.
  if (pid > 0 && (lifelineFd >= 0 || !wait))
    addProcessTimes(pid, lostUserUs, lostSystemUs);

  if (pid > 0 && lifelineFd >= 0) {
    killForkedHelper(wait);
    setHelper(-2);
    return;
  }

  if (pid > 0) {
    const pid_t helperPid = pid;
    kill(helperPid, SIGKILL);
    // ended: a later run() would need a new helper. Before the wait, which
    // frees the pid.
    setHelper(-2);
    int st = 0;

    if (!wait)
      return;

    while (waitpid(helperPid, &st, 0) < 0 && errno == EINTR) {
    }

    status = st;
  }
}

void NativeCpu::shutdown() {
  if (!real) {
    killHelper();
    return;
  }

  // From the exec call, the thread holds the lock already; from main() after an
  // error it does not.
  std::unique_lock<std::mutex> l(lock, std::defer_lock);

  if (!currentLock || !currentLock->owns_lock())
    l.lock();

  ended = true;
  killHelper();
  wakeAll();
}
} // namespace native
#endif
