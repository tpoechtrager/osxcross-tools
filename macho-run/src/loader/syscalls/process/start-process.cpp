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

// Starting a program: posix_spawn and execve.
#include "core/machine.h"
#include "guest/darwin-errors.h"
#include "guest/darwin-flags.h"
#include "signals/signals.h"
#include "support/color.h"
#include "support/cpu-affinity.h"
#include "support/own-descriptors.h"
#include "support/path.h"
#include "support/terminal-settings.h"
#include "syscalls/blocking.h"
#include "syscalls/files/host-stat.h"
#include "syscalls/mach-session.h"
#include "syscalls/process/exec-errors.h"
#include "syscalls/process/start-process.h"
#include "syscalls/syscalls.h"
#include <cerrno>
#include <csignal>
#include <cstring>
#include <memory>
#include <fcntl.h>
#include <pthread.h>
#include <spawn.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <system_error>
#include <unistd.h>

extern char **environ;

std::vector<std::string> Syscalls::pointerVector(uint64_t addr) {
  std::vector<std::string> out;

  if (!addr)
    return out;

  const size_t argMax = 1024 * 1024; // ARG_MAX of Darwin
  size_t total = 0;

  for (int i = 0; i < 131072; i++) {
    uint64_t ptr = machine.mem().readWord(
        addr + (uint64_t)i * machine.arch().ws, machine.arch().ws);
    if (!ptr)
      return out;

    out.push_back(machine.mem().cstring(ptr, argMax));
    total += out.back().size() + 1;

    if (total > argMax)
      break;
  }

  throw std::system_error(E2BIG, std::generic_category());
}

std::vector<std::string> Syscalls::processEnv(uint64_t addr) {
  std::vector<std::string> out;

  for (auto &item : pointerVector(addr)) {
    size_t eq = item.find('=');

    if (eq != std::string::npos && eq > 0)
      out.push_back(item);
  }

  return out;
}

static void hostSigset(uint32_t darwin, sigset_t *out) {
  sigemptyset(out);

  for (int i = 1; i < 32; i++) {
    int h = Signals::toHost(i);

    if ((darwin >> (i - 1) & 1) && h)
      sigaddset(out, h);
  }
}

// The signals of the child: the mask of the guest (a new loader takes it from
// the host, see Signals) and the signals to reset to the default action. The
// loader ignores SIGPIPE, the guest may not: a host program must not inherit
// what only the loader ignores.
static void childSignals(const Syscalls::SpawnAttr *attr, bool abortIgnored,
                         sigset_t *mask, sigset_t *def) {
  if (attr)
    hostSigset(attr->sigmask, mask);
  else
    sigemptyset(mask);

  if (attr && (attr->flags & SPAWN_SET_SIG_DEF))
    hostSigset(attr->sigdefault, def);
  else
    sigemptyset(def);

  for (int i = 1; i < 32; i++) {
    int h = Signals::toHost(i);
    struct sigaction old;

    if (h && h != SIGKILL && h != SIGSTOP &&
        !(attr && (attr->sigignored >> (i - 1) & 1)) &&
        (h == SIGABRT
             ? abortIgnored
             : sigaction(h, nullptr, &old) == 0 && old.sa_handler == SIG_IGN)) {
      sigaddset(def, h);
    }
  }
}

void Syscalls::adoptInherited() {
  children.adoptInherited();

  descriptors.adoptInherited();
}

// Whether this process holds an fcntl lock on the file of FD.
static bool holdsRecordLock(int fd) {
  FILE *f = fopen(("/proc/self/fdinfo/" + std::to_string(fd)).c_str(), "re");

  if (!f)
    return false;

  char line[256];
  bool locked = false;

  while (!locked && fgets(line, sizeof line, f))
    locked = strncmp(line, "lock:", 5) == 0 && strstr(line, "POSIX");

  fclose(f);
  return locked;
}

// Starts another program. A Mach-O file (Clang's own executable for -cc1, or
// another tool of the toolchain) runs through this loader again, with the guest
// environment. Anything else, such as the ELF linker of the host or a script
// with a #! line, is started by the host as it is: the file actions, the guest
// environment, the working directory and the descriptors are the guest's. The
// child inherits the guest descriptors without FD_CLOEXEC. Returns the pid
// (spawn); exec returns only on failure. A failure is an errno in the
// exception.
int Syscalls::startProcess(bool exec, std::string path,
                           std::vector<std::string> argv,
                           std::vector<std::string> env,
                           const std::vector<SpawnAction> *actions,
                           const SpawnAttr *attr) {
  std::string self = selfExePath();

  // A relative path is looked up in the working directory that the file actions
  // set for the child.
  std::string childDir;

  if (actions) {
    for (auto &a : *actions) {
      if (a.kind == Action::CHDIR) {
        childDir = a.path[0] == '/' || childDir.empty()
                       ? a.path
                       : joinPath(childDir, a.path);
      } else if (a.kind == Action::FCHDIR) {
        std::string d;

        if (!hostDescriptorPath(a.fd, d))
          childDir = d;
      }
    }
  }

  auto inChild = [&](const std::string &p) {
    return childDir.empty() || p.empty() || p[0] == '/' ? p
                                                        : joinPath(childDir, p);
  };

  std::string file = inChild(path);

#ifdef __APPLE__
  // A macOS host runs Mach-O files itself: only the program of this run is
  // emulated again.
  auto emulated = [&](const std::string &p) {
    char rp1[4096], rp2[4096];
    return realpath(p.c_str(), rp1) &&
           realpath(machine.options().program.c_str(), rp2) &&
           !strcmp(rp1, rp2);
  };
#else
  auto emulated = [](const std::string &p) { return isMachO(p); };
#endif
  bool again = emulated(file);

  // The host cannot execute a script whose #! line names a Mach-O program: run
  // that program through the loader, with the arguments that macOS passes. As
  // on macOS, it cannot be a script itself.
  std::vector<std::string> words;

  if (!again && access(file.c_str(), X_OK) == 0 && shebangWords(file, words) &&
      emulated(inChild(words[0]))) {
    again = true;
    words.push_back(path);
    words.insert(words.end(), argv.begin() + (argv.empty() ? 0 : 1),
                 argv.end());
    argv = words;
    path = argv[0];
    file = inChild(path);
  }

  const bool loader = !self.empty() && again;

  // An execve of another macho-run in this process hands over the terminal
  // settings; taken back when it fails.
  struct HandOver {
    int fd = -1;

    ~HandOver() {
      if (fd >= 0)
        terminal::execFailed();
    }
  } terminal;

  if (loader) {
    // the loader itself is executable, the program must be too
    if (access(file.c_str(), X_OK) != 0)
      throw std::system_error(errno, std::generic_category());

    // --clean-env: the program's environment is what --env gives, not that of
    // the new loader.
    std::vector<std::string> a = {self, "--clean-env", "--timeout",
                                  fmt("%g", machine.options().timeout)};

    if (machine.options().fixedClock)
      a.push_back("--fixed-clock");

    if (!machine.options().ptrauth)
      a.push_back("--no-ptrauth");

    if (machine.options().ptrauthNoted)
      a.push_back("--ptrauth-noted");

    if (!machine.options().runtimesNoted.empty()) {
      a.push_back("--runtimes-noted");
      a.push_back(machine.options().runtimesNoted);
    }

    // The program that an execve of the directly started one runs is still the
    // user's own process.
    if (!exec || machine.options().guestChild) {
      a.push_back("--guest-child");
    } else if ((terminal.fd = terminal::prepareExec()) >= 0) {
      a.push_back("--terminal-fd");
      a.push_back(fmt("%d", terminal.fd));
    }

    // The new loader chooses the mode for the file again, unless the mode was
    // asked for.
    if (machine.options().nativeForced)
      a.push_back("--native");
    else if (machine.options().unicornForced)
      a.push_back("--unicorn");
    else if (machine.options().dynarmicForced)
      a.push_back("--dynarmic");

#if HAVE_DYNARMIC
    if (machine.options().dynarmicNoted)
      a.push_back("--dynarmic-noted");

    if (machine.options().quiet)
      a.push_back("--quiet-run");

    if (machine.options().binfmt)
      a.push_back("--binfmt-started");

    a.push_back(fmt("--code-cache=%llu:",
                    (unsigned long long)machine.options().codeCacheSize) +
                machine.options().codeCacheDir);
#endif

    if (machine.options().greenThreads)
      a.push_back("--green-threads");

    if (machine.options().unicornNoted)
      a.push_back("--unicorn-noted");

    if (machine.options().cpuWarned)
      a.push_back("--cpu-warned");

    // execve keeps the children, and the new program may wait for them.
    if (exec) {
      for (int pid : children.all()) {
        a.push_back("--child");
        a.push_back(fmt("%d", pid));
      }

      // With real threads it is gone before the execve.
      if (!machine.cpu().realThreads() && machine.cpu().hostPid() > 0) {
        a.push_back("--old-helper");
        a.push_back(fmt("%d", machine.cpu().hostPid()));
      }
    }

    for (auto &kv : env) {
      a.push_back("--env");
      a.push_back(kv);
    }

    for (auto &dd : machine.options().libDir) {
      a.push_back("--lib-dir");
      a.push_back(dd);
    }

    if (!argv.empty() && argv[0] != path) {
      a.push_back("--argv0");
      a.push_back(argv[0]);
    }

    a.push_back("--");
    a.push_back(path);
    a.insert(a.end(), argv.begin() + (argv.empty() ? 0 : 1), argv.end());
    argv = a;
    path = self;
  }

  if (machine.traceOut) {
    std::string s;

    for (size_t i = 0; i < argv.size() && i < 6; i++)
      s += (i ? ", " : "") + ("'" + argv[i] + "'");

    fprintf(machine.traceOut, "launch %s [%s]\n", path.c_str(), s.c_str());
    fflush(machine.traceOut);
  }

  std::vector<char *> av, ev;

  for (auto &s : argv)
    av.push_back(const_cast<char *>(s.c_str()));

  av.push_back(nullptr);

  for (auto &s : env)
    ev.push_back(const_cast<char *>(s.c_str()));

  // A child macho-run joins the Mach IPC directory of this run
  // (syscalls/mach.cpp).
  std::string machEnv = "MACHO_RUN_MACH_SESSION=" + machSessionDir();

  // Its loader reads MACHO_RUN_OS_VERSION too. The first entry wins over one in
  // the guest environment.
  const std::string &osVersion = machine.options().osVersionText;
  std::string versionEnv = "MACHO_RUN_OS_VERSION=" + osVersion;

  // And the switch and the diagnosis of the replaced instructions
  // (cpu/native/patch.cpp).
  std::vector<std::string> patchEnv;

  for (const char *name : {"MACHO_RUN_PATCH", "MACHO_RUN_INSN_COUNTS"})
    if (const char *value = getenv(name))
      patchEnv.push_back(std::string(name) + "=" + value);

  if (loader) {
    ev.push_back(const_cast<char *>(machEnv.c_str()));

    for (auto &v : patchEnv)
      ev.insert(ev.begin(), const_cast<char *>(v.c_str()));

    if (!osVersion.empty())
      ev.insert(ev.begin(), const_cast<char *>(versionEnv.c_str()));
  }

  ev.push_back(nullptr);
  sigset_t mask, def;
  childSignals(attr, machine.signals().hostIgnoresAbort(), &mask, &def);

#ifdef __linux__
  native::RunnerAffinity::ForSpawn affinity;
#endif

  if (!exec) {
    // The host would run a script whose interpreter is a script.
    if (!loader && execError(file) == ENOEXEC)
      throw std::system_error(ENOEXEC, std::generic_category());

    children.prepareChildTimes();
  }

  if (exec) {
    bool helperEnded = false;

    if (int e = execError(path))
      throw std::system_error(e, std::generic_category());

    // no thread of the helper may outlive the program that this replaces
    if (machine.cpu().realThreads()) {
#ifdef __linux__
      // the program could not go on after the call of the host
      if (execTooBig(path, av, ev))
        throw std::system_error(E2BIG, std::generic_category());
#endif

      helperEnded = !machine.cpu().prepareExec();
    }

    children
        .reportTimes(); // of the helper that ran this program: execve ends it

    struct sigaction dfl, old[32];
    sigset_t oldMask;
    memset(&dfl, 0, sizeof(dfl));
    dfl.sa_handler = SIG_DFL;

    // execve resets a handler of SIGABRT itself; a sigaction could wait for a
    // posix_spawn of another thread.
    if (!machine.signals().hostIgnoresAbort())
      sigdelset(&def, SIGABRT);

    for (int s = 1; s < 32; s++)
      if (sigismember(&def, s) == 1)
        sigaction(s, &dfl, &old[s]);

    pthread_sigmask(SIG_SETMASK, &mask, &oldMask);
    descriptors.inheritForExec(true);
    execve(path.c_str(), av.data(), ev.data());
    int e = errno;
    descriptors.inheritForExec(false);
    pthread_sigmask(SIG_SETMASK, &oldMask, nullptr);

    for (int s = 1; s < 32; s++)
      if (sigismember(&def, s) == 1)
        sigaction(s, &old[s], nullptr);

    if (helperEnded) {
      fprintf(stderr, "%s execve %s failed after the helper ended: %s\n",
              color::Style().error("macho-run:").c_str(), path.c_str(),
              strerror(e));
      _exit(EXIT_INTERNAL);
    }

    throw std::system_error(e, std::generic_category());
  }

  const uint32_t flags = attr ? attr->flags : 0;
#ifndef POSIX_SPAWN_SETSID // FreeBSD: posix_spawn cannot start a session
  if (flags & SPAWN_SET_SID)
    throw std::system_error(EINVAL, std::generic_category());
#endif

  posix_spawnattr_t sa;
  posix_spawnattr_init(&sa);
  short hf = POSIX_SPAWN_SETSIGMASK | POSIX_SPAWN_SETSIGDEF;

  if (flags & SPAWN_RESET_IDS)
    hf |= POSIX_SPAWN_RESETIDS;

  if (flags & SPAWN_SET_PGROUP) {
    hf |= POSIX_SPAWN_SETPGROUP;
    posix_spawnattr_setpgroup(&sa, attr->pgroup);
  }

#ifdef POSIX_SPAWN_SETSID
  if (flags & SPAWN_SET_SID)
    hf |= POSIX_SPAWN_SETSID;
#endif

  posix_spawnattr_setsigmask(&sa, &mask);
  posix_spawnattr_setsigdefault(&sa, &def);
  posix_spawnattr_setflags(&sa, hf);

  posix_spawn_file_actions_t fa;
  posix_spawn_file_actions_init(&fa);

  // The open of a FIFO waits for the other end, maybe in another thread of the
  // program, and posix_spawn returns only after the file actions. The other
  // threads run meanwhile. They can then close and reuse descriptors, so the
  // child gets them from copies that only the loader knows.
  bool waits = false;

  if (actions && (machine.cpu().realThreads() || CallWorkers::onWorker())) {
    for (auto &a : *actions) {
      struct stat st;

      waits |= a.kind == Action::OPEN && !(a.arg & O_NONBLOCK) &&
               stat(inChild(a.path).c_str(), &st) == 0 && S_ISFIFO(st.st_mode);
    }
  }

  struct Copies {
    // the number in the child and the copy
    std::vector<std::pair<int, int>> fds;

    ~Copies() {
      for (auto &fd : fds)
        close(fd.second);
    }
  } copies;
  // the file actions refuse a copy above the limit of the program
  std::unique_ptr<LoaderFdLimit> raised;

  if (waits) {
    raised.reset(new LoaderFdLimit);
    std::set<int> all = descriptors.opened();
    all.insert({0, 1, 2});

    for (int fd : all) {
      // closing a copy would drop the lock: the child gets the descriptor
      // itself
      if (holdsRecordLock(fd)) {
        if (fd > 2 && !descriptors.closesOnExec(fd) &&
            !(flags & SPAWN_CLOEXEC_DEFAULT))
          posix_spawn_file_actions_adddup2(&fa, fd, fd);

        continue;
      }

      int copy = fcntl(fd, F_DUPFD_CLOEXEC, fdBase());

      if (copy < 0 && errno != EBADF) {
        const int e = errno;

        posix_spawn_file_actions_destroy(&fa);
        posix_spawnattr_destroy(&sa);
        throw std::system_error(e, std::generic_category());
      }

      if (copy >= 0) {
        copies.fds.emplace_back(fd, copy);
        posix_spawn_file_actions_adddup2(&fa, copy, fd);
      }
    }
  }

  // Clears close-on-exec in the child only.
  auto inherit = [&fa](int fd) {
#ifdef __APPLE__
    posix_spawn_file_actions_addinherit_np(&fa, fd);
#else
    posix_spawn_file_actions_adddup2(&fa, fd, fd);
#endif
  };

  // POSIX_SPAWN_CLOEXEC_DEFAULT: only the descriptors that the file actions
  // name reach the child.
  const bool closeDefault = flags & SPAWN_CLOEXEC_DEFAULT;

  if (!closeDefault && !waits) {
    for (int fd : descriptors.opened())
      if (fd > 2 && !descriptors.closesOnExec(fd))
        inherit(fd);
  }

  std::set<int> named;

  if (actions) {
    for (auto &a : *actions) {
      switch (a.kind) {
      case Action::DUP2:
        posix_spawn_file_actions_adddup2(&fa, a.fd, a.arg);
        named.insert(a.arg);
        break;

      case Action::OPEN:
        posix_spawn_file_actions_addopen(&fa, a.fd, a.path.c_str(), a.arg,
                                         (mode_t)a.mode);
        named.insert(a.fd);
        break;

      case Action::CLOSE:
        // Darwin fails with EBADF for a descriptor that is not open; glibc
        // ignores it.
        if (!(a.fd >= 0 &&
              (descriptors.mayBeUsed(a.fd) || named.count(a.fd)))) {
          posix_spawn_file_actions_destroy(&fa);
          posix_spawnattr_destroy(&sa);
          throw std::system_error(EBADF, std::generic_category());
        }

        posix_spawn_file_actions_addclose(&fa, a.fd);
        named.erase(a.fd);
        break;

      case Action::INHERIT:
        inherit(a.fd);
        named.insert(a.fd);
        break;

      case Action::CHDIR:
#if (defined(__APPLE__) && __MAC_OS_X_VERSION_MIN_REQUIRED >= 260000) ||       \
    defined(__OpenBSD__)
        // macOS 26 deprecates the _np name, OpenBSD has none
        posix_spawn_file_actions_addchdir(&fa, a.path.c_str());
#else
        posix_spawn_file_actions_addchdir_np(&fa, a.path.c_str());
#endif
        break;

      case Action::FCHDIR:
#if (defined(__APPLE__) && __MAC_OS_X_VERSION_MIN_REQUIRED >= 260000) ||       \
    defined(__OpenBSD__)
        // macOS 26 deprecates the _np name, OpenBSD has none
        posix_spawn_file_actions_addfchdir(&fa, a.fd);
#else
        posix_spawn_file_actions_addfchdir_np(&fa, a.fd);
#endif
        break;
      }
    }
  }

  // Standard descriptors never have close-on-exec on the host. One that took
  // the number of a closed one was made with it.
  for (int fd = 0; fd <= 2 && !waits; fd++)
    if ((closeDefault || descriptors.closesOnExec(fd)) && !named.count(fd))
      posix_spawn_file_actions_addclose(&fa, fd);
    else
      fcntl(fd, F_SETFD, 0);

  // The dup2 of a copy has cleared close-on-exec: close what the child must not
  // get.
  for (auto &fd : copies.fds)
    if ((closeDefault || descriptors.closesOnExec(fd.first)) &&
        !named.count(fd.first))
      posix_spawn_file_actions_addclose(&fa, fd.first);

  raised.reset();

  pid_t pid;
  auto spawn = [&] {
    return posix_spawn(&pid, path.c_str(), &fa, &sa, av.data(), ev.data());
  };
  int rc = waits ? unlocked(machine, spawn, false) : spawn();
  posix_spawn_file_actions_destroy(&fa);
  posix_spawnattr_destroy(&sa);

  if (rc)
    throw std::system_error(rc, std::generic_category());

  return pid;
}
