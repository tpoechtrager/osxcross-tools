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

// The command line of a new loader: the options of this run that it inherits,
// and the program.
#include "core/machine.h"
#include "support/terminal-settings.h"
#include "syscalls/process/children.h"
#include "syscalls/process/start-process.h"
#include <cerrno>
#include <system_error>
#include <unistd.h>

void ProcessStart::useLoader(bool exec) {
  // the loader itself is executable, the program must be too
  if (access(file.c_str(), X_OK) != 0)
    throw std::system_error(errno, std::generic_category());

  // --clean-env: the program's environment is what --env gives, not that of
  // the new loader.
  std::vector<std::string> a = {self, "--clean-env", "--timeout",
                                fmt("%g", machine.options().timeout)};

  addRunOptions(a);
  addProcessOptions(a, exec);
  addCpuOptions(a);

  // execve keeps the children, and the new program may wait for them.
  if (exec)
    addChildren(a);

  addProgram(a);
  argv = a;
  path = self;
}

void ProcessStart::addRunOptions(std::vector<std::string> &a) const {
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
}

void ProcessStart::addProcessOptions(std::vector<std::string> &a, bool exec) {
  // The program that an execve of the directly started one runs is still the
  // user's own process.
  if (!exec || machine.options().guestChild) {
    a.push_back("--guest-child");
  } else if ((terminalFd = terminal::prepareExec()) >= 0) {
    a.push_back("--terminal-fd");
    a.push_back(fmt("%d", terminalFd));
  }
}

void ProcessStart::addCpuOptions(std::vector<std::string> &a) const {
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
}

void ProcessStart::addChildren(std::vector<std::string> &a) const {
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

void ProcessStart::addProgram(std::vector<std::string> &a) const {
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
}
