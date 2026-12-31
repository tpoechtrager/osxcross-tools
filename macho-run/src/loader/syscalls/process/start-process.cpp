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
static void childSignals(const SpawnAttr *attr, bool abortIgnored,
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

ProcessStart::ProcessStart(Machine &machine, Children &children,
                           Descriptors &descriptors, std::string path,
                           std::vector<std::string> argv,
                           std::vector<std::string> env,
                           const std::vector<SpawnAction> *actions,
                           const SpawnAttr *attr)
    : machine(machine), children(children), descriptors(descriptors),
      path(std::move(path)), argv(std::move(argv)), env(std::move(env)),
      actions(actions), attr(attr) {}

ProcessStart::~ProcessStart() {
  if (terminalFd >= 0)
    terminal::execFailed();
}

std::string ProcessStart::inChild(const std::string &p) const {
  return childDir.empty() || p.empty() || p[0] == '/' ? p
                                                      : joinPath(childDir, p);
}

void ProcessStart::findFile() {
  self = selfExePath();

  // A relative path is looked up in the working directory that the file actions
  // set for the child.
  if (actions) {
    for (auto &a : *actions) {
      if (a.kind == ActionKind::CHDIR) {
        childDir = a.path[0] == '/' || childDir.empty()
                       ? a.path
                       : joinPath(childDir, a.path);
      } else if (a.kind == ActionKind::FCHDIR) {
        std::string d;

        if (!hostDescriptorPath(a.fd, d))
          childDir = d;
      }
    }
  }

  file = inChild(path);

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

  loader = !self.empty() && again;
}

void ProcessStart::prepare(bool exec) {
  findFile();

  if (loader)
    useLoader(exec);

  traceLaunch();
  buildPointers();
}

void ProcessStart::traceLaunch() const {
  if (machine.traceOut) {
    std::string s;

    for (size_t i = 0; i < argv.size() && i < 6; i++)
      s += (i ? ", " : "") + ("'" + argv[i] + "'");

    fprintf(machine.traceOut, "launch %s [%s]\n", path.c_str(), s.c_str());
    fflush(machine.traceOut);
  }
}

void ProcessStart::buildPointers() {
  for (auto &s : argv)
    av.push_back(const_cast<char *>(s.c_str()));

  av.push_back(nullptr);

  for (auto &s : env)
    ev.push_back(const_cast<char *>(s.c_str()));

  // A child macho-run joins the Mach IPC directory of this run
  // (syscalls/mach.cpp).
  machEnv = "MACHO_RUN_MACH_SESSION=" + machSessionDir();

  // Its loader reads MACHO_RUN_OS_VERSION too. The first entry wins over one in
  // the guest environment.
  const std::string &osVersion = machine.options().osVersionText;
  versionEnv = "MACHO_RUN_OS_VERSION=" + osVersion;

  // And the switch and the diagnosis of the replaced instructions
  // (cpu/native/patch.cpp).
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
}

void ProcessStart::exec() {
  prepare(true);

  sigset_t mask, def;
  childSignals(attr, machine.signals().hostIgnoresAbort(), &mask, &def);

#ifdef __linux__
  native::RunnerAffinity::ForSpawn affinity;
#endif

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

  children.reportTimes(); // of the helper that ran this program: execve ends it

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

int ProcessStart::spawn() {
  prepare(false);

  sigset_t mask, def;
  childSignals(attr, machine.signals().hostIgnoresAbort(), &mask, &def);

#ifdef __linux__
  native::RunnerAffinity::ForSpawn affinity;
#endif

  // The host would run a script whose interpreter is a script.
  if (!loader && execError(file) == ENOEXEC)
    throw std::system_error(ENOEXEC, std::generic_category());

  children.prepareChildTimes();

  const uint32_t flags = attr ? attr->flags : 0;
#ifndef POSIX_SPAWN_SETSID // FreeBSD: posix_spawn cannot start a session
  if (flags & SPAWN_SET_SID)
    throw std::system_error(EINVAL, std::generic_category());
#endif

  SpawnObjects o;
  setAttributes(o.attributes, mask, def);

  // The open of a FIFO waits for the other end, maybe in another thread of the
  // program, and posix_spawn returns only after the file actions. The other
  // threads run meanwhile. They can then close and reuse descriptors, so the
  // child gets them from copies that only the loader knows.
  const bool waits = opensFifo();

  Copies copies;
  // the file actions refuse a copy above the limit of the program
  std::unique_ptr<LoaderFdLimit> raised;

  if (waits) {
    raised.reset(new LoaderFdLimit);
    copyDescriptors(o.actions, flags, copies);
  }

  // POSIX_SPAWN_CLOEXEC_DEFAULT: only the descriptors that the file actions
  // name reach the child.
  const bool closeDefault = flags & SPAWN_CLOEXEC_DEFAULT;

  if (!closeDefault && !waits)
    inheritDescriptors(o.actions);

  std::set<int> named;
  addActions(o.actions, named);
  closeDescriptors(o.actions, closeDefault, waits, copies, named);
  raised.reset();

  pid_t pid;
  auto start = [&] {
    return posix_spawn(&pid, path.c_str(), &o.actions, &o.attributes, av.data(),
                       ev.data());
  };

  if (int rc = waits ? unlocked(machine, start, false) : start())
    throw std::system_error(rc, std::generic_category());

  return pid;
}

void ProcessStart::setAttributes(posix_spawnattr_t &sa, const sigset_t &mask,
                                 const sigset_t &def) const {
  const uint32_t flags = attr ? attr->flags : 0;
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
}
