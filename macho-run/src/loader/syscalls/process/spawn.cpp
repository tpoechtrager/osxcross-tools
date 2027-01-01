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

// The calls that start a program: execve and posix_spawn.
#include "core/machine.h"
#include "guest/darwin-errors.h"
#include "guest/darwin-flags.h"
#include "support/path.h"
#include "syscalls/blocking.h"
#include "syscalls/process/start-process.h"
#include "syscalls/process/process-calls.h"
#include "syscalls/syscalls.h"
#include <cerrno>
#include <set>
#include <fcntl.h>
#include <sys/stat.h>
#include <system_error>
#include <unistd.h>

std::vector<std::string> ProcessCalls::pointerVector(uint64_t addr) {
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

std::vector<std::string> ProcessCalls::processEnv(uint64_t addr) {
  std::vector<std::string> out;

  for (auto &item : pointerVector(addr)) {
    size_t eq = item.find('=');

    if (eq != std::string::npos && eq > 0)
      out.push_back(item);
  }

  return out;
}

// execve(path, argv, envp) and, without 'execve', execv(path, argv). Returns
// only on failure.
int64_t ProcessCalls::exec(bool execve, uint64_t path, uint64_t argv,
                           uint64_t envp, uint64_t signalSets) {
  try {
    std::vector<std::string> env;

    if (!execve) {
      for (auto &kv : machine.options().env)
        if (kv.find('=') != std::string::npos)
          env.push_back(kv);
    } else {
      env = processEnv(envp);
    }

    // execve passes the signal mask and the ignored signals of the program (two
    // uint32_t).
    SpawnAttr attr;
    uint32_t sig[2];

    if (execve && signalSets && machine.mem().read(signalSets, sig, 8)) {
      attr.sigmask = sig[0];
      attr.sigignored = sig[1];
    }

    ProcessStart(machine, children, descriptors, machine.mem().path(path),
                 pointerVector(argv), env, nullptr, execve ? &attr : nullptr)
        .exec();
  } catch (std::system_error &e) {
    return -processError(e.code().value());
  }
}

ProcessCalls::SpawnRequest ProcessCalls::readSpawnRequest(uint64_t block) {
  Memory &m = machine.mem();
  uint64_t q[6];
  uint32_t cf[2], at[6];
  m.mustRead(block, q, 40);
  m.mustRead(block + 40, cf, 8);
  m.mustRead(block + 48, &q[5], 8);
  m.mustRead(block + 56, at, 24);
  SpawnRequest r;
  r.path = q[0];
  r.argv = q[1];
  r.envp = q[2];
  r.actions = q[3];
  r.pidOut = q[4];
  r.searchPath = q[5];
  r.count = cf[0];
  r.flags = cf[1];
  SpawnAttr &attr = r.attr;
  attr.flags = at[0];
  attr.pgroup = (int32_t)at[1];
  attr.sigmask = at[2];
  attr.sigdefault = at[3];
  attr.sigignored = at[4];

  if (r.count > 4096 || (r.flags & ~1u))
    throw std::system_error(EINVAL, std::generic_category());

  const uint32_t known = SPAWN_RESET_IDS | SPAWN_SET_PGROUP |
                         SPAWN_SET_SIG_DEF | SPAWN_SET_SIG_MASK |
                         SPAWN_SET_EXEC | SPAWN_DISABLE_ASLR | SPAWN_SET_SID |
                         SPAWN_CLOEXEC_DEFAULT;

  // POSIX_SPAWN_START_SUSPENDED, the scheduler flags, private flags
  if (attr.flags & ~known)
    throw std::system_error(ENOTSUP, std::generic_category());

  return r;
}

std::vector<SpawnAction> ProcessCalls::readActions(uint64_t addr,
                                                   uint32_t count) {
  Memory &m = machine.mem();
  std::vector<SpawnAction> actions;

  for (uint32_t i = 0; i < count; i++) {
    uint32_t k[4];
    uint64_t ap;
    m.mustRead(addr + i * 24ull, k, 16);
    m.mustRead(addr + i * 24ull + 16, &ap, 8);
    const auto action = static_cast<ActionKind>(k[0]);

    if (action == ActionKind::DUP2) {
      actions.push_back(SpawnAction{action, (int)k[1], (int)k[2], 0, ""});
    } else if (action == ActionKind::OPEN) {
      actions.push_back(SpawnAction{action, (int)k[1], hostOpenFlags(k[2]),
                                    (int)k[3], m.path(ap)});
    } else if (action == ActionKind::CLOSE || action == ActionKind::INHERIT ||
               action == ActionKind::FCHDIR) {
      actions.push_back(SpawnAction{action, (int)k[1], 0, 0, ""});
    } else if (action == ActionKind::CHDIR) {
      actions.push_back(SpawnAction{action, -1, 0, 0, m.path(ap)});
    } else {
      throw std::system_error(EINVAL, std::generic_category());
    }
  }

  return actions;
}

void ProcessCalls::deferForFifo(const std::vector<SpawnAction> &actions) {
  // Green threads: a worker opens a FIFO. Its path can depend on the actions
  // before.
  bool moved = false;

  for (auto &a : actions) {
    struct stat st;
    moved |= a.kind == ActionKind::CHDIR || a.kind == ActionKind::FCHDIR;

    if (a.kind == ActionKind::OPEN && !(a.arg & O_NONBLOCK) &&
        (moved || (stat(a.path.c_str(), &st) == 0 && S_ISFIFO(st.st_mode)))) {
      syscalls.beforeWait();
    }
  }
}

// posix_spawnp searches the PATH of the caller, not the one in envp.
int ProcessCalls::startFromPath(
    const std::string &program, uint64_t searchPath,
    const std::function<int(const std::string &)> &start) {
  int failure = 0;
  std::string pathenv = searchPath
                            ? machine.mem().cstring(searchPath, 1024 * 1024)
                            : "/usr/bin:/bin";
  size_t i = 0;

  if (program.empty())
    throw std::system_error(ENOENT, std::generic_category());

  for (;;) {
    size_t j = pathenv.find(':', i);
    std::string dir =
        pathenv.substr(i, j == std::string::npos ? std::string::npos : j - i);

    try {
      return start(joinPath(dir.empty() ? "." : dir, program));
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
}

// posix_spawn(pid, path, actions, attr, argv, envp) and posix_spawnp. The
// runtime passes them as a block (macho-runtime/libc/process/process.c).
int64_t ProcessCalls::spawn(uint64_t block) {
  try {
    const SpawnRequest r = readSpawnRequest(block);
    auto argv = pointerVector(r.argv);
    auto env = processEnv(r.envp);
    const std::vector<SpawnAction> actions = readActions(r.actions, r.count);
    deferForFifo(actions);

    std::string program = machine.mem().path(r.path);
    Children::Starting call(children);
    const bool setExec = r.attr.flags & SPAWN_SET_EXEC;
    const bool search = r.flags & 1; // posix_spawnp
    ExecActions view(machine, descriptors, files);

    auto run = [&](const std::string &file,
                   const std::vector<std::string> &args) {
      if (setExec)
        ProcessStart(machine, children, descriptors, file, args, env, nullptr,
                     &r.attr)
            .exec(view.directory(), [&] { view.commit(r.attr); });

      return ProcessStart(machine, children, descriptors, file, args, env,
                          &actions, &r.attr)
          .spawn();
    };

    auto start = [&](const std::string &file) {
      try {
        return run(file, argv);
      } catch (std::system_error &e) {
        if (!search || e.code().value() != ENOEXEC)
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
      view.run(actions);

    const int pid = search && program.find('/') == std::string::npos
                        ? startFromPath(program, r.searchPath, start)
                        : start(program);

    children.childStarted(pid);

    if (r.pidOut) {
      int32_t p32 = pid;
      machine.mem().mustWrite(r.pidOut, &p32, 4);
    }

    return 0;
  } catch (std::system_error &e) {
    return processError(e.code().value());
  }
}

// legacy posix_spawn(pid*, path, actions, attr, argv, envp)
int64_t ProcessCalls::spawnLegacy(uint64_t r0, uint64_t r1, uint64_t r2) {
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
    return darwin::NOT_SUPPORTED;
  } // ENOTSUP

  try {
    Children::Starting call(children);
    int pid =
        ProcessStart(machine, children, descriptors, m.path(r1),
                     pointerVector(argvp), processEnv(envp), nullptr, nullptr)
            .spawn();
    children.childStarted(pid);

    if (r0) {
      int32_t p32 = pid;
      m.mustWrite(r0, &p32, 4);
    }

    return 0;
  } catch (std::system_error &e) {
    return processError(e.code().value());
  }
}
