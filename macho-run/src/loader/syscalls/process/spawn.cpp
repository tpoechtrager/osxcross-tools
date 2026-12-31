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

// The calls of posix_spawn.
#include "core/machine.h"
#include "guest/darwin-errors.h"
#include "guest/darwin-flags.h"
#include "support/path.h"
#include "syscalls/blocking.h"
#include "syscalls/process/start-process.h"
#include "syscalls/syscalls.h"
#include <cerrno>
#include <set>
#include <fcntl.h>
#include <sys/stat.h>
#include <system_error>
#include <unistd.h>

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
    Children::Starting call(children);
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

    children.childStarted(pid);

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
    Children::Starting call(children);
    int pid = startProcess(false, m.path(r1), pointerVector(argvp),
                           processEnv(envp), nullptr);
    children.childStarted(pid);

    if (r0) {
      int32_t p32 = pid;
      m.mustWrite(r0, &p32, 4);
    }

    machine.setRet(0);
  } catch (std::system_error &e) {
    machine.setRet(processError(e.code().value()));
  }
}
