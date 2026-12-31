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

#ifndef OSXCROSS_MACHO_RUN_CORE_OPTIONS_H
#define OSXCROSS_MACHO_RUN_CORE_OPTIONS_H

// The options of the loader as the rest of it sees them. driver/options.cpp
// parses them.

#include <cstdint>
#include <string>
#include <vector>

// One run's options: from the command line, the environment and the loader of a
// parent process. Machine owns a copy and changes a few of them during the run,
// such as cpu for an image of another architecture.
struct Options {
  std::string cpu;
  std::string arch; // --arch: the slice of a universal binary
  bool cpuGiven = false;
  double timeout = 0;    // seconds, 0 for none
  uint64_t maxInsns = 0; // 0 for no limit
  std::vector<std::string> env;

  bool checkAlign = false;
  int stackMb = 8;
  std::vector<std::string> libDir;
  int slice = 20000;  // threads: instructions after which the next thread runs
  int sliceUs = 1000; // --native: microseconds after which the next thread runs
  bool trace = false;
  // --trace=FILE: the log goes to this file instead of stderr
  std::string traceFile;
  // selectMode(): the program runs on the CPU of the host
  bool native = false;
  bool nativeForced = false; // --native: native or an error
  // --unicorn, or MACHO_RUN_UNICORN=1 of macho-binfmt
  bool unicornForced = false;
  // The experimental dynarmic backend runs the program: selectMode(), or
  // --dynarmic.
  bool dynarmic = false;
  // --dynarmic (not in the usage text): dynarmic or an error
  bool dynarmicForced = false;
  // MACHO_RUN_QUIET=1, or from the loader of the parent (--unicorn-noted,
  // --dynarmic-noted, --cpu-warned, not in the usage text): no line about
  // Unicorn or dynarmic, no warning about the CPU (nor about a missing runtime,
  // see runtimesNoted).
  bool unicornNoted = false;
  bool dynarmicNoted = false;
  bool cpuWarned = false;
#if HAVE_DYNARMIC
  // The directory for the translations of dynarmic ("": none), and the size in
  // MB that they may have together: from the environment, or from
  // --code-cache=SIZE:DIRECTORY of the loader of the parent (not in the usage
  // text).
  std::string codeCacheDir;
  uint64_t codeCacheSize = 1024;
#endif
  // MACHO_RUN_QUIET=1, or --quiet-run from the loader of the parent (not in the
  // usage text)
  bool quiet = false;
  // Started through binfmt_misc, or by a program that was (--binfmt-started,
  // not in the usage text): the user has no command line for options such as
  // --unicorn.
  bool binfmt = false;
  // --guest-child (from the loader of the parent): a program of the emulator
  // waits for this process, so a fault ends it by the signal of Darwin and not
  // by the exit status of the loader. Also set in the child of fork.
  bool guestChild = false;
  // The descriptor of terminal::prepareExec() after an execve
  // (--terminal-fd, not in the usage text), or -1.
  int terminalFd = -1;
  // From before an execve, not in the usage text: the children of the program
  // (--child) and the helper of --native that ran it (--old-helper), or 0.
  std::vector<int> children;
  int oldHelper = 0;
  // the clocks stand still: gettimeofday and time are 0, clock_gettime counts
  // calls
  bool fixedClock = false;
  // MACHO_RUN_OS_VERSION: the macOS version that macOS programs see, as major *
  // 10000 + minor * 100 + patch (0: not set), and its text for the loader of a
  // child process.
  unsigned osVersion = 0;
  std::string osVersionText;
  // --native: threads take turns on one CPU (otherwise each runs on a host
  // thread)
  bool greenThreads = false;
  // --no-ptrauth: arm64e programs run without pointer authentication
  bool ptrauth = true;
  // --ptrauth-noted, from the loader of the parent: it has said so already
  bool ptrauthNoted = false;
  // The missing runtimes that need no warning any more, each as ",name,", or
  // "*" for none (MACHO_RUN_QUIET=1). --runtimes-noted, from the loader of the
  // parent.
  std::string runtimesNoted;
  int gdbPort = -1; // --gdb PORT: wait for a debugger (0: a free port)
  std::string program;
  // argv[0] of the guest: the program, the name that a binfmt_misc start was
  // given, or the one of an exec or spawn of another macho-run (--argv0).
  std::string argv0;
  // SIGPIPE was ignored when macho-run started; the loader itself always
  // ignores it
  bool ignoresSigpipe = false;
  // binfmt_misc flag O: the kernel has opened the program (it may not be
  // readable by path)
  int execFd = -1;
  std::vector<std::string> args;
};

#endif // OSXCROSS_MACHO_RUN_CORE_OPTIONS_H
