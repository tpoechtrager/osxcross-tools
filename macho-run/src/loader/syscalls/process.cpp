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
#include "guest/darwin-errors.h"
#include "guest/darwin-flags.h"
#include "signals/signals.h"
#include "support/color.h"
#include "support/cpu-affinity.h"
#include "support/own-descriptors.h"
#include "support/path.h"
#include "support/process-times.h"
#include "support/terminal-settings.h"
#include "syscalls/blocking.h"
#include "syscalls/files/host-stat.h"
#include "syscalls/mach-session.h"
#include "syscalls/syscalls.h"
#include <algorithm>
#include <sys/stat.h>
#include <sys/time.h>
#include <cerrno>
#include <climits>
#include <csignal>
#include <cstring>
#include <memory>
#include <dirent.h>
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <spawn.h>
#include <sys/resource.h>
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

// Darwin's posix_spawn flags.
enum SpawnFlag : uint32_t {
  SPAWN_RESET_IDS = 0x1,
  SPAWN_SET_PGROUP = 0x2,
  SPAWN_SET_SIG_DEF = 0x4,
  SPAWN_SET_SIG_MASK = 0x8,
  SPAWN_SET_EXEC = 0x40,
  SPAWN_DISABLE_ASLR = 0x100, // private flag of Darwin, accepted and ignored
  SPAWN_SET_SID = 0x400,
  SPAWN_CLOEXEC_DEFAULT = 0x4000,
};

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

// Descriptors that the parent left open across exec belong to the guest, as on
// Darwin: pipes and files that a guest passed to this one, or redirections of
// the shell. On the host they get close-on-exec like the others.
void Syscalls::adoptInherited() {
  children.insert(machine.options().children.begin(),
                  machine.options().children.end());
  // the loader before the execve may have reaped some after it listed them
  forgetReaped();

  // The program would get it as a child of its own from wait().
  const pid_t helper = machine.options().oldHelper;

  if (helper > 0 && waitpid(helper, nullptr, WNOHANG) == 0) {
    kill(helper, SIGKILL);
    waitpid(helper, nullptr, 0);
  }

  std::vector<int> fds;
#ifdef __linux__
  if (DIR *d = opendir("/proc/self/fd")) {
    while (dirent *e = readdir(d))
      if (e->d_name[0] != '.')
        fds.push_back(atoi(e->d_name));

    closedir(d);
  }
#endif

  if (fds.empty()) {
    long max = sysconf(_SC_OPEN_MAX);

    for (int fd = 3; fd < (max > 0 && max < 65536 ? max : 65536); fd++)
      fds.push_back(fd);
  }

  // A standard descriptor can be a socket too, such as the channel to a parent.
  for (int fd = 0; fd <= 2; fd++) {
    struct stat st;

    if (fstat(fd, &st) == 0 && S_ISSOCK(st.st_mode))
      descriptors.markSocket(fd);
  }

  for (int fd : fds) {
    int fl = fd > 2 ? fcntl(fd, F_GETFD) : -1;

    if (fl >= 0 && !(fl & FD_CLOEXEC))
      descriptors.addAboveStandard(fd);
  }
}

// Gives the host descriptors the guest's FD_CLOEXEC state for an execve (on),
// or takes it back (off).
void Syscalls::inheritForExec(bool on) {
  for (int fd : descriptors.opened())
    if (fd > 2 && !descriptors.closesOnExec(fd))
      fcntl(fd, F_SETFD, on ? 0 : FD_CLOEXEC);

  // A pipe or file that took the number of a closed standard descriptor was
  // made with close-on-exec on the host.
  for (int fd = 0; fd <= 2; fd++)
    fcntl(fd, F_SETFD, on && descriptors.closesOnExec(fd) ? FD_CLOEXEC : 0);
}

// Whether the file of SIZE bytes that starts with the N bytes at HEAD is an ELF
// file without its whole header or program headers, which Linux refuses.
static bool truncatedElf(const char *head, size_t n, uint64_t size) {
  if (n < 4 || memcmp(head,
                      "\x7f"
                      "ELF",
                      4) != 0) {
    return false;
  }

  const bool wide = n > 4 && head[4] == 2, big = n > 5 && head[5] == 2;

  if (n < (wide ? 64u : 52u))
    return true;

  auto number = [&](size_t at, size_t bytes) {
    uint64_t v = 0;

    for (size_t i = 0; i < bytes; i++)
      v = v << 8 | (unsigned char)head[at + (big ? i : bytes - 1 - i)];

    return v;
  };

  const uint64_t offset = number(wide ? 32 : 28, wide ? 8 : 4);
  const uint64_t table = number(wide ? 54 : 42, 2) * number(wide ? 56 : 44, 2);
  return !table || offset > size || table > size - offset;
}

// The errno that execve of PATH fails with on Darwin or will most likely fail
// with here, or 0. In native mode with real threads the helper has ended before
// the call of the host, and the program could not go on. A shell runs a file
// itself after ENOEXEC.
static int execError(const std::string &path) {
  struct stat st;
  char head[256] = "";

  if (access(path.c_str(), X_OK) != 0 || stat(path.c_str(), &st) != 0)
    return errno;

  if (!S_ISREG(st.st_mode))
    return EACCES;

  int fd = open(path.c_str(), O_RDONLY | O_CLOEXEC);

  if (fd < 0)
    return 0; // a program may be executable without being readable

  ssize_t n = read(fd, head, sizeof(head) - 1);
  close(fd);

  if (n < 0)
    return errno;

  std::string line(head, (size_t)n);
  line = line.substr(0, line.find('\n'));

  if (truncatedElf(head, (size_t)n, (uint64_t)st.st_size))
    return ENOEXEC;

  // text; the host may have a handler for another binary format
  if (line.compare(0, 2, "#!") != 0) {
    return line.find('\0') == std::string::npos && line.compare(0, 4,
                                                                "\x7f"
                                                                "ELF") != 0
               ? ENOEXEC
               : 0;
  }

  size_t from = line.find_first_not_of(" \t", 2);

  if (from == std::string::npos)
    return ENOEXEC;

  std::string interpreter =
      line.substr(from, line.find_first_of(" \t", from) - from);

  if (access(interpreter.c_str(), X_OK) != 0)
    return errno;

  // Darwin does not run a script whose interpreter is a script; Linux does.
  char magic[64] = "";
  struct stat is = {};
  fd = open(interpreter.c_str(), O_RDONLY | O_CLOEXEC);

  if (fd < 0 || fstat(fd, &is) != 0) {
    if (fd >= 0)
      close(fd);

    return 0;
  }

  n = read(fd, magic, sizeof magic);
  close(fd);

  if (!S_ISREG(is.st_mode))
    return EACCES;

  if (n >= 2 && !memcmp(magic, "#!", 2))
    return ENOEXEC;

  return n > 0 && truncatedElf(magic, (size_t)n, (uint64_t)is.st_size) ? ENOEXEC
                                                                       : 0;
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

#ifdef __linux__
// Whether Linux would fail execve of PATH with E2BIG. One string takes at most
// 32 pages with its NUL. All strings together, the path included, and a pointer
// for each take at most a quarter of the stack limit, at least 128 KiB and at
// most 6 MiB. A #! script adds its interpreter and replaces argv[0] by its
// path.
static bool execTooBig(const std::string &path, const std::vector<char *> &av,
                       const std::vector<char *> &ev) {
  const size_t stringMax = 32 * (size_t)sysconf(_SC_PAGESIZE);
  size_t used = path.size() + 1, pointers = 0;

  for (const auto *list : {&av, &ev}) {
    for (const char *s : *list) {
      if (!s)
        break;

      const size_t n = strlen(s) + 1;

      if (n > stringMax)
        return true;

      used += n;
      pointers += sizeof(char *);
    }
  }

  std::vector<std::string> words;

  if (shebangWords(path, words)) {
    used += path.size() + 1 - (av[0] ? strlen(av[0]) + 1 : 0);

    for (auto &w : words)
      used += w.size() + 1;
  }

  const size_t argMax = 128 * 1024, stackShare = 6 * 1024 * 1024;
  struct rlimit stack;
  size_t limit = stackShare;

  if (getrlimit(RLIMIT_STACK, &stack) == 0 && stack.rlim_cur / 4 < limit)
    limit = stack.rlim_cur / 4;

  return used + pointers > std::max(limit, argMax);
}
#endif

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
      for (int pid : children) {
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

    prepareChildTimes();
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

    reportTimes(); // of the helper that ran this program: execve ends it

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
    inheritForExec(true);
    execve(path.c_str(), av.data(), ev.data());
    int e = errno;
    inheritForExec(false);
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

// The file actions and attributes of posix_spawn with POSIX_SPAWN_SETEXEC,
// applied to this process before the exec.
void Syscalls::applyActions(const std::vector<SpawnAction> &actions,
                            const SpawnAttr *attr) {
  auto fail = [](int e) {
    throw std::system_error(e, std::generic_category());
  };
  auto own = [this](int fd) {
    descriptors.addAboveStandard(fd);
    descriptors.setCloseOnExec(fd, false);
  };
  auto guestFd = [this](int fd) { return descriptors.mayBeUsed(fd); };
  std::set<int> named;

  for (auto &a : actions) {
    switch (a.kind) {
    case Action::DUP2:
      if (!guestFd(a.fd) || a.arg < 0)
        fail(EBADF);

      if (dup2(a.fd, a.arg) < 0)
        fail(errno);

      own(a.arg);
      named.insert(a.arg);
      break;

    case Action::OPEN: {
      // The open of a FIFO waits, maybe for another thread of the program.
      int fd = unlocked(
          machine,
          [&] {
            return open(a.path.c_str(), a.arg | O_CLOEXEC, (mode_t)a.mode);
          },
          false);

      if (fd < 0)
        fail(errno);

      if (fd != a.fd) {
        int r = dup2(fd, a.fd);
        int e = errno;
        close(fd);

        if (r < 0)
          fail(e);
      }

      own(a.fd);
      named.insert(a.fd);
      break;
    }

    case Action::CLOSE:
      if (guestFd(a.fd)) {
        // Everything noted for the descriptor goes, as with close(): the number
        // can be used again if the exec fails.
        files.close(a.fd);
      } else if (!named.count(a.fd)) {
        fail(EBADF);
      }

      named.erase(a.fd);
      break;

    case Action::INHERIT:
      if (!guestFd(a.fd))
        fail(EBADF);

      descriptors.setCloseOnExec(a.fd, false);
      named.insert(a.fd);
      break;

    case Action::CHDIR:
      if (chdir(a.path.c_str()) != 0)
        fail(errno);

      break;

    case Action::FCHDIR:
      if (!guestFd(a.fd) || fchdir(a.fd) != 0)
        fail(guestFd(a.fd) ? errno : EBADF);

      break;
    }
  }

  if (attr->flags & SPAWN_CLOEXEC_DEFAULT) {
    for (int fd = 0; fd <= 2; fd++)
      if (!named.count(fd))
        descriptors.setCloseOnExec(fd, true);

    for (int fd : descriptors.opened())
      if (!named.count(fd))
        descriptors.setCloseOnExec(fd, true);
  }

  if ((attr->flags & SPAWN_SET_PGROUP) && setpgid(0, attr->pgroup) != 0)
    fail(errno);

  if ((attr->flags & SPAWN_SET_SID) && setsid() < 0)
    fail(errno);
}

// posix_spawn: fixed-width guest request (macho-runtime/libc/process/process.c)
void Syscalls::sysSpawn(uint64_t r0) {
  Memory &m = machine.mem();

  try {
    uint64_t q[6];
    uint32_t cf[2], at[6];
    m.mustRead(r0, q, 40);
    m.mustRead(r0 + 40, cf, 8);
    m.mustRead(r0 + 48, &q[5], 8);
    m.mustRead(r0 + 56, at, 24);
    uint64_t path = q[0], argvp = q[1], envp = q[2], actionsp = q[3],
             pidp = q[4], searchp = q[5];
    uint32_t count = cf[0], flags = cf[1];
    SpawnAttr attr;
    attr.flags = at[0];
    attr.pgroup = (int32_t)at[1];
    attr.sigmask = at[2];
    attr.sigdefault = at[3];
    attr.sigignored = at[4];

    if (count > 4096 || (flags & ~1u))
      throw std::system_error(EINVAL, std::generic_category());

    const uint32_t known = SPAWN_RESET_IDS | SPAWN_SET_PGROUP |
                           SPAWN_SET_SIG_DEF | SPAWN_SET_SIG_MASK |
                           SPAWN_SET_EXEC | SPAWN_DISABLE_ASLR | SPAWN_SET_SID |
                           SPAWN_CLOEXEC_DEFAULT;

    // POSIX_SPAWN_START_SUSPENDED, the scheduler flags, private flags
    if (attr.flags & ~known)
      throw std::system_error(ENOTSUP, std::generic_category());

    auto argv = pointerVector(argvp);
    auto env = processEnv(envp);
    std::vector<SpawnAction> actions;

    for (uint32_t i = 0; i < count; i++) {
      uint32_t k[4];
      uint64_t ap;
      m.mustRead(actionsp + i * 24ull, k, 16);
      m.mustRead(actionsp + i * 24ull + 16, &ap, 8);
      const auto action = static_cast<Action>(k[0]);

      if (action == Action::DUP2) {
        actions.push_back(SpawnAction{action, (int)k[1], (int)k[2], 0, ""});
      } else if (action == Action::OPEN) {
        actions.push_back(SpawnAction{action, (int)k[1], hostOpenFlags(k[2]),
                                      (int)k[3], m.path(ap)});
      } else if (action == Action::CLOSE || action == Action::INHERIT ||
                 action == Action::FCHDIR) {
        actions.push_back(SpawnAction{action, (int)k[1], 0, 0, ""});
      } else if (action == Action::CHDIR) {
        actions.push_back(SpawnAction{action, -1, 0, 0, m.path(ap)});
      } else {
        throw std::system_error(EINVAL, std::generic_category());
      }
    }

    // Green threads: a worker opens a FIFO. Its path can depend on the actions
    // before.
    bool moved = false;

    for (auto &a : actions) {
      struct stat st;
      moved |= a.kind == Action::CHDIR || a.kind == Action::FCHDIR;

      if (a.kind == Action::OPEN && !(a.arg & O_NONBLOCK) &&
          (moved || (stat(a.path.c_str(), &st) == 0 && S_ISFIFO(st.st_mode)))) {
        beforeWait();
      }
    }

    std::string program = m.path(path);
    Starting call(*this);
    const bool setExec = attr.flags & SPAWN_SET_EXEC;
    int pid = -1;

    auto run = [&](const std::string &file,
                   const std::vector<std::string> &args) {
      if (setExec)
        startProcess(true, file, args, env, nullptr, &attr);

      return startProcess(false, file, args, env, &actions, &attr);
    };

    auto start = [&](const std::string &file) {
      try {
        return run(file, argv);
      } catch (std::system_error &e) {
        if (!(flags & 1) || e.code().value() != ENOEXEC)
          throw;
      }

      // Like Darwin's posix_spawnp: the shell runs a file that exec does not
      // know.
      std::vector<std::string> args = {"sh", file};
      args.insert(args.end(), argv.begin() + (argv.empty() ? 0 : 1),
                  argv.end());
      return run("/bin/sh", args);
    };

    if (setExec)
      applyActions(actions, &attr);

    // posix_spawnp searches the PATH of the caller, not the one in envp.
    if ((flags & 1) && program.find('/') == std::string::npos) {
      int failure = 0;
      std::string pathenv =
          searchp ? m.cstring(searchp, 1024 * 1024) : "/usr/bin:/bin";
      size_t i = 0;

      if (program.empty())
        throw std::system_error(ENOENT, std::generic_category());

      for (;;) {
        size_t j = pathenv.find(':', i);
        std::string dir = pathenv.substr(
            i, j == std::string::npos ? std::string::npos : j - i);

        try {
          pid = start(joinPath(dir.empty() ? "." : dir, program));
          failure = 0;
          break;
        } catch (std::system_error &e) {
          int en = e.code().value();

          if (en != ENOENT && en != ENOTDIR && en != EACCES)
            throw;

          if (!failure || en == EACCES)
            failure = en;
        }

        if (j == std::string::npos) {
          throw std::system_error(failure ? failure : ENOENT,
                                  std::generic_category());
        }

        i = j + 1;
      }
    } else {
      pid = start(program);
    }

    childStarted(pid);

    if (pidp) {
      int32_t p32 = pid;
      m.mustWrite(pidp, &p32, 4);
    }

    machine.setRet(0);
  } catch (std::system_error &e) {
    machine.setRet(processError(e.code().value()));
  }
}

// legacy posix_spawn(pid*, path, actions, attr, argv, envp)
void Syscalls::sysSpawnLegacy(uint64_t r0, uint64_t r1, uint64_t r2) {
  Memory &m = machine.mem();
  uint64_t attr, argvp, envp;

  if (machine.arch().reg64) {
    attr = machine.reg(Reg::ARG3);
    argvp = machine.reg(Reg::ARG4);
    envp = machine.reg(Reg::ARG5);
  } else {
    attr = machine.reg(Reg::ARG3);
    argvp = m.readWord(machine.reg(Reg::SP), 4);
    envp = m.readWord(machine.reg(Reg::SP) + 4, 4);
  }

  if (r2 || attr) {
    machine.setRet(darwin::NOT_SUPPORTED);
    return;
  } // ENOTSUP

  try {
    Starting call(*this);
    int pid = startProcess(false, m.path(r1), pointerVector(argvp),
                           processEnv(envp), nullptr);
    childStarted(pid);

    if (r0) {
      int32_t p32 = pid;
      m.mustWrite(r0, &p32, 4);
    }

    machine.setRet(0);
  } catch (std::system_error &e) {
    machine.setRet(processError(e.code().value()));
  }
}

// The calls release the lock of the loader. The new process can end, and
// another thread can reap it, before they return.
Syscalls::Starting::Starting(Syscalls &c) : c(c) { c.starting++; }

Syscalls::Starting::~Starting() {
  if (!--c.starting)
    c.earlyReaped.clear();

  c.waitsChanged();
}

void Syscalls::childStarted(int pid) {
  startedChild = true;

  if (!earlyReaped.erase(pid)) {
    children.insert(pid);
    waitsChanged();
  }

  // It may have ended and been reaped before this.
  if (machine.signals().noChildWait() && machine.options().native)
    forgetReaped();
}

void Syscalls::childReaped(int pid) {
  if (!children.erase(pid) && starting)
    earlyReaped.insert(pid);

  waitsChanged();
}

void Syscalls::forgetReaped() {
  const std::set<int> all = children;

  for (int pid : all) {
    siginfo_t si;

    if (waitid(P_PID, pid, &si, WEXITED | WNOHANG | WNOWAIT) != 0 &&
        errno == ECHILD) {
      uint64_t user = 0, system = 0; // nobody waits for it: drop them
      takeChildTimes(pid, user, system);
      childReaped(pid);
    }
  }
}

// The helper is a child of the loader too, so the host does not end a wait for
// any child with ECHILD after the last one of the program: the timer thread
// interrupts it, and sysWait returns the error.
void Syscalls::waitsChanged() {
  const bool end = childWaits && children.empty() && !starting;

  if (end != childless) {
    childless = end;
    machine.signals().interruptWaits(end);
  }
}

Signals &Syscalls::signals() { return machine.signals(); }

bool Syscalls::otherProcesses() const {
  return machine.options().guestChild || startedChild || !children.empty();
}

bool Syscalls::childRunning() const {
  for (int pid : children) {
    siginfo_t si;
    si.si_pid = 0;

    if (waitid(P_PID, pid, &si, WEXITED | WNOHANG | WNOWAIT) == 0 &&
        si.si_pid == 0) {
      return true;
    }
  }

  return false;
}

std::vector<int> Syscalls::selectedChildren(int pid) const {
  std::vector<int> selected;

  for (int c : children) {
    if (pid == -1 ||
        (pid > 0 ? c == pid : getpgid(c) == (pid ? -pid : getpgrp()))) {
      selected.push_back(c);
    }
  }

  return selected;
}

static void addTime(struct timeval &t, uint64_t us) {
  const struct timeval add = {(time_t)(us / 1000000),
                              (suseconds_t)(us % 1000000)};
  timeradd(&t, &add, &t);
}

// CPU time that the kernel does not count for the children of this process:
// with --native the program of a child runs in its helper, which is not a child
// of the child's loader, or which the loader does not reap when it ends. The
// loader of the child leaves those times in a file "t<pid>" in the directory of
// the run, and the parent reads it when it reaps the child. A child that
// SIGKILL ends leaves none.
static std::string timesFile(int pid) {
  return machSessionDir() + "/t" + std::to_string(pid);
}

void Syscalls::prepareChildTimes() {
  if (machine.options().native)
    mkdir(machSessionDir().c_str(), 0700);
}

void Syscalls::reportTimes() {
  if (!machine.options().native || ownsMachSession())
    return; // the first process of the run has no loader that waits for it

  uint64_t user = childUserUs, system = childSystemUs;
  machine.cpu().takeHelperTimes(user, system);

  if (!user && !system)
    return;

  LoaderFdLimit raised;
  // Appended: a program that replaces itself with execve has reported before.
  int fd = open(timesFile(getpid()).c_str(),
                O_WRONLY | O_APPEND | O_CREAT | O_NOFOLLOW | O_CLOEXEC, 0600);

  if (fd >= 0) {
    dprintf(fd, "%llu %llu\n", (unsigned long long)user,
            (unsigned long long)system);
    close(fd);
  }

  childUserUs = childSystemUs = 0;
}

// The times that the reaped child PID has left.
void Syscalls::takeChildTimes(int pid, uint64_t &user, uint64_t &system) {
  if (!machine.options().native)
    return;

  const std::string path = timesFile(pid);
  LoaderFdLimit raised;
  FILE *f = fopen(path.c_str(), "re");

  if (!f)
    return;

  unsigned long long u, s;

  while (fscanf(f, "%llu %llu", &u, &s) == 2) {
    user += u;
    system += s;
  }

  fclose(f);
  unlink(path.c_str());
}

// waitpid() that leaves the child waitable (waitid with WNOWAIT), with the
// status word of the host.
static pid_t peekChild(pid_t pid, int *status, int options) {
  siginfo_t si;
  si.si_pid = 0;

  if (waitid(pid == -1          ? P_ALL
             : pid < -1 || !pid ? P_PGID
                                : P_PID,
             pid == -1 ? 0
             : !pid    ? getpgrp()
             : pid < 0 ? -pid
                       : pid,
             &si, options | WNOWAIT) != 0) {
    return -1;
  }

  if (!si.si_pid)
    return 0;

  switch (si.si_code) {
  case CLD_EXITED:
    *status = (si.si_status & 0xff) << 8;
    break;
  case CLD_KILLED:
  case CLD_DUMPED:
    *status = si.si_status | (si.si_code == CLD_DUMPED ? 0x80 : 0);
    break;
  case CLD_CONTINUED:
    *status = 0xffff;
    break;
  default:
    *status = (si.si_status & 0xff) << 8 | 0x7f;
  }

  return si.si_pid;
}

// wait4(pid, status, options, usage): Darwin's options and status word; usage
// is the 64-bit layout of macho-runtime/libc/process/process.c. With WNOWAIT
// the options are those of waitid() and no usage is given.
void Syscalls::sysWait(uint64_t r0, uint64_t r1, uint64_t r2) {
  const uint64_t usage = machine.reg(Reg::ARG3);
  const int32_t pid = (int32_t)(r0 & 0xffffffff);
  r2 &= 0xffffffff;

  const bool peek = r2 & 0x20; // WNOWAIT, with WEXITED 4 and WSTOPPED 8

  // WNOHANG 1, WUNTRACED 2, WCONTINUED 0x10
  if (r2 & ~(peek ? 0x3full : 0x13ull)) {
    machine.setRet(-EINVAL);
    return;
  }

  const int options = (r2 & 1 ? WNOHANG : 0) | (r2 & 0x10 ? WCONTINUED : 0) |
                      (peek ? (r2 & 4 ? WEXITED : 0) | (r2 & 8 ? WSTOPPED : 0)
                       : r2 & 2 ? WUNTRACED
                                : 0);

  // With --native the helper is a child of the loader too, and never ends
  // before it: a wait that selects it must not block on it or report it. It
  // stays in the group that the loader started in.
  const pid_t helper = machine.options().native ? machine.cpu().hostPid() : 0;
  const bool any =
      helper > 0 &&
      (pid == -1 || (pid <= 0 && getpgid(helper) == (pid ? -pid : getpgrp())));
  machine.signals().dropReaped();

  if (any && !starting && selectedChildren(pid).empty()) {
    machine.setRet(-ECHILD);
    return;
  }

  willNotBlock = options & WNOHANG;
  beforeWait(); // before the changes below

  // SA_NOCLDWAIT with --native, where the host does not reap (see
  // Signals::noChildWait): wait for the children that are meant, reap them
  // without a status, and fail with ECHILD as xnu does.
  if (machine.options().native && machine.signals().noChildWait()) {
    bool running = false;

    for (int c : selectedChildren(pid)) {
      int st;
      pid_t r;

      auto wait = [&] { return wait4(c, &st, options, nullptr); };

      if (int64_t g = blockingCall(machine, true, r, wait)) {
        machine.setRet(g);
        return;
      }

      // the handler may have reaped it
      if (r == c || (r < 0 && errno == ECHILD)) {
        // nobody waits for this child: drop them
        uint64_t user = 0, system = 0;
        takeChildTimes(c, user, system);
        childReaped(c);
      } else if (r == 0) { // WNOHANG: still running
        running = true;
      }
    }

    machine.setRet(running ? 0 : -ECHILD);
    return;
  }

  int status = 0;
  struct rusage ru;
  pid_t got;

  // waitpid() without the helper: a stop or continue of it is taken and left
  // out.
  auto hostWait = [&](int o) -> pid_t {
    for (;;) {
      const pid_t r =
          peek ? peekChild(pid, &status, o) : wait4(pid, &status, o, &ru);

      if (r <= 0 || r != helper || WIFEXITED(status) || WIFSIGNALED(status))
        return r;

      if (peek) {
        int ignored;
        waitpid(r, &ignored, WNOHANG | WUNTRACED | WCONTINUED);
      }
    }
  };

  // A process group: the host would go on waiting after the last child of the
  // program left the group, which it does not report. So the loader looks again
  // and again, after up to 10 ms.
  const bool looks = pid != -1 && pid <= 0 && !(options & WNOHANG);
  const bool counted = any && !looks;
  int64_t interrupted = 0;
  int error = 0;

  if (counted) {
    childWaits++;
    waitsChanged();
  }

  for (int pause = 1;; pause = std::min(pause * 2, 10)) {
    interrupted = blockingCall(machine, true, got, [&]() -> pid_t {
      if (counted && childless) {
        errno = ECHILD;
        return -1;
      }

      return hostWait(options | (looks ? WNOHANG : 0));
    });
    error = errno;

    if (!looks || interrupted || got != 0)
      break;

    if (!starting && selectedChildren(pid).empty()) {
      got = -1;
      error = ECHILD;
      break;
    }

    int slept;
    interrupted = blockingCall(machine, true, slept,
                               [&] { return poll(nullptr, 0, pause); });

    if (interrupted)
      break;
  }

  if (counted) {
    childWaits--;
    waitsChanged();
  }

  if (interrupted) {
    machine.setRet(interrupted);
    return;
  }

  if (got < 0) {
    machine.setRet(-processError(error));
    return;
  }

  // SIGCHLD was ignored, or got SA_NOCLDWAIT, while the thread waited, and the
  // host gave it the child before the handler reaped it: the child is gone
  // without a status, and the wait goes on.
  if (got > 0 && machine.options().native && machine.signals().noChildWait() &&
      (WIFEXITED(status) || WIFSIGNALED(status))) {
    if (peek)
      waitpid(got, nullptr, WNOHANG);

    uint64_t user = 0, system = 0;
    takeChildTimes(got, user, system);
    childReaped(got);
    sysWait(r0, r1, r2);
    return;
  }

  if (got && !peek && (WIFEXITED(status) || WIFSIGNALED(status))) {
    childReaped(got);

    uint64_t user = 0, system = 0;
    takeChildTimes(got, user, system);
    childUserUs += user;
    childSystemUs += system;
    addTime(ru.ru_utime, user);
    addTime(ru.ru_stime, system);
  }

  if (r1 && got) {
    int32_t s = Signals::darwinStatus(status);
    machine.mem().mustWrite(r1, &s, 4);
  }

  if (usage && got && !peek)
    writeUsage(usage, ru);

  machine.setRet(got);
}

// struct rusage as 18 int64 values: user and system time (seconds,
// microseconds), then the 14 counters. ru_maxrss is in bytes on Darwin and in
// KiB on Linux.
void Syscalls::writeUsage(uint64_t addr, const struct rusage &ru) {
  int64_t v[18] = {(int64_t)ru.ru_utime.tv_sec,
                   (int64_t)ru.ru_utime.tv_usec,
                   (int64_t)ru.ru_stime.tv_sec,
                   (int64_t)ru.ru_stime.tv_usec,
#ifdef __APPLE__
                   (int64_t)ru.ru_maxrss,
#else
                   (int64_t)ru.ru_maxrss * 1024,
#endif
                   ru.ru_ixrss,
                   ru.ru_idrss,
                   ru.ru_isrss,
                   ru.ru_minflt,
                   ru.ru_majflt,
                   ru.ru_nswap,
                   ru.ru_inblock,
                   ru.ru_oublock,
                   ru.ru_msgsnd,
                   ru.ru_msgrcv,
                   ru.ru_nsignals,
                   ru.ru_nvcsw,
                   ru.ru_nivcsw};
  machine.mem().mustWrite(addr, v, sizeof(v));
}

// Darwin's resource numbers: CPU 0, FSIZE 1, DATA 2, STACK 3, CORE 4, AS 5,
// MEMLOCK 6, NPROC 7, NOFILE 8.
static int hostResource(uint64_t r) {
#ifndef RLIMIT_AS // OpenBSD; Darwin's RLIMIT_AS is its RLIMIT_RSS
  const int RLIMIT_AS = RLIMIT_RSS;
#endif
  static const int Map[] = {RLIMIT_CPU,     RLIMIT_FSIZE, RLIMIT_DATA,
                            RLIMIT_STACK,   RLIMIT_CORE,  RLIMIT_AS,
                            RLIMIT_MEMLOCK, RLIMIT_NPROC, RLIMIT_NOFILE};
  return r < sizeof(Map) / sizeof(Map[0]) ? Map[r] : -1;
}

static const uint64_t DarwinRlimInfinity = (1ull << 63) - 1;
// The hard limit of descriptors that the program set; fdBase() caps it.
static uint64_t programHardFds = DarwinRlimInfinity;

// Process ids and resource limits. The result is the value or a negative errno.
void Syscalls::sysProcess(uint64_t op, uint64_t a, uint64_t b) {
  Memory &m = machine.mem();
  // Integer arguments are 32 bits; arm64_32 leaves the upper half of the
  // register undefined.
  const int ia = (int32_t)a, ib = (int32_t)b;
  auto ret = [&](long v) { machine.setRet(v < 0 ? -processError(errno) : v); };

  switch (op) {
  case 0:
    machine.setRet(getuid());
    return;

  case 1:
    machine.setRet(geteuid());
    return;

  case 2:
    machine.setRet(getgid());
    return;

  case 3:
    machine.setRet(getegid());
    return;

  case 4: { // getgroups(a, b)
    int n = ia;

    if (n < 0) {
      machine.setRet(-EINVAL);
      return;
    }

    std::vector<gid_t> g(n ? n : 1);
    int got = getgroups(n, g.data());

    if (got > 0 && n) {
      std::vector<uint32_t> out(g.begin(), g.begin() + got);
      m.mustWrite(b, out.data(), got * 4);
    }

    ret(got);
    return;
  }

  case 5:
    ret(getpgid(ia));
    return;

  case 6:
    if (int r = setpgid(ia, ib)) {
      ret(r);
      return;
    }

    if (ia == 0 || ia == getpid())
      machine.cpu().setGroup(getpgrp());

    machine.setRet(0);
    return;

  case 7:
    ret(getsid(ia));
    return;

  case 8: {
    const pid_t sid = setsid();

    if (sid > 0)
      machine.cpu().setGroup(0);

    ret(sid);
    return;
  }

  case 9:    // getrlimit(a, uint64_t b[2])
  case 10: { // setrlimit
    int res = hostResource((uint32_t)a);
    uint64_t v[2];
    struct rlimit rl;

    if (res < 0) {
      machine.setRet(-EINVAL);
      return;
    }

    if (op == 9) {
      if (getrlimit(res, &rl) != 0) {
        ret(-1);
        return;
      }

      v[0] = rl.rlim_cur == RLIM_INFINITY || rl.rlim_cur > DarwinRlimInfinity
                 ? DarwinRlimInfinity
                 : rl.rlim_cur;
      v[1] = rl.rlim_max == RLIM_INFINITY || rl.rlim_max > DarwinRlimInfinity
                 ? DarwinRlimInfinity
                 : rl.rlim_max;

      if (res == RLIMIT_NOFILE) // the descriptors above are the loader's
        v[1] = std::min({v[1], programHardFds, (uint64_t)fdBase()});

      // the stack of the main thread is --stack-mb, whatever the host allows
      if (res == RLIMIT_STACK)
        v[0] = v[1] = stackSize;

      m.mustWrite(b, v, 16);
      machine.setRet(0);
      return;
    }

    m.mustRead(b, v, 16);

    if (v[0] > v[1]) {
      machine.setRet(-EINVAL);
      return;
    }

    if (res == RLIMIT_STACK) { // cannot change the stack of the running program
      machine.setRet(v[0] == stackSize && v[1] == stackSize ? 0 : -EPERM);
      return;
    }

    if (res == RLIMIT_NOFILE) {
      // The host keeps its hard limit, which the loader needs.
      struct rlimit host;

      if (v[1] > (uint64_t)fdBase()) {
        machine.setRet(-EPERM);
        return;
      }

      if (getrlimit(res, &host) != 0) {
        ret(-1);
        return;
      }

      host.rlim_cur = v[0];
      programHardFds = v[1];
      ret(setrlimit(res, &host));
      return;
    }

    rl.rlim_cur = v[0] >= DarwinRlimInfinity ? RLIM_INFINITY : v[0];
    rl.rlim_max = v[1] >= DarwinRlimInfinity ? RLIM_INFINITY : v[1];
    ret(setrlimit(res, &rl));
    return;
  }

  case 11: { // getrusage(a, b): RUSAGE_SELF 0, RUSAGE_CHILDREN -1 as on Linux
    struct rusage ru;
    int who = ia;

    if (who != RUSAGE_SELF && who != RUSAGE_CHILDREN) {
      machine.setRet(-EINVAL);
      return;
    }

    if (getrusage(who, &ru) != 0) {
      ret(-1);
      return;
    }

    // With --native the program runs in the helper: add its times to those of
    // the loader, which works for it.
    if (who == RUSAGE_SELF && machine.cpu().hostPid() > 0) {
      uint64_t user = 0, system = 0;
      addProcessTimes(machine.cpu().hostPid(), user, system);
      addTime(ru.ru_utime, user);
      addTime(ru.ru_stime, system);
    } else if (who == RUSAGE_CHILDREN) {
      addTime(ru.ru_utime, childUserUs);
      addTime(ru.ru_stime, childSystemUs);
    }

    writeUsage(b, ru);
    machine.setRet(0);
    return;
  }
  }

  machine.setRet(-EINVAL);
}
