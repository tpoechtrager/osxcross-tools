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

// parseOptions(). The options that are not in the usage text are those that the
// loader of a parent process passes to that of a child, see core/options.h.

#include "driver/options.h"
#include "driver/build-info.h"
#include "driver/mode.h"
#include "macho/file.h"
#include "support/color.h"
#include "support/error.h"
#include "support/own-descriptors.h"
#include "support/path.h"
#include <cstdlib>
#include <fcntl.h>
#include <cerrno>
#include <cstring>
#include <fstream>
#include <sys/stat.h>
#include <unistd.h>
#ifdef __linux__
#include <sys/auxv.h>
#endif

extern char **environ;

// A script with a #! line runs its interpreter, with the arguments that execve
// passes on macOS. The kernel does this for a binfmt_misc start and the loader
// of the parent for the programs that a program starts.
static void useInterpreter(Options &o) {
  char magic[2] = "";
  std::ifstream(o.program, std::ios::binary).read(magic, sizeof magic);

  if (magic[0] != '#' || magic[1] != '!')
    return;

  std::vector<std::string> words;
  std::string problem;

  if (!shebangWords(o.program, words))
    problem = "the #! line has no interpreter or does not end within 512 bytes";
  else if (access(words[0].c_str(), X_OK) != 0)
    problem = "interpreter " + words[0] + ": " + strerror(errno);
  else if (!isMachO(words[0]))
    problem = "interpreter " + words[0] + " is not a macOS program";

  if (!problem.empty()) {
    const color::Style style;
    fprintf(stderr, "%s %s: %s\n", style.error("macho-run:").c_str(),
            o.program.c_str(), problem.c_str());
    exit(EXIT_BAD_IMAGE);
  }

  words.push_back(o.program);
  words.insert(words.end(), o.args.begin(), o.args.end());
  o.program = o.argv0 = words[0];
  o.args.assign(words.begin() + 1, words.end());
}

// Before the mode is chosen: that takes the bytes of the header for an
// architecture. A file that cannot be read gets its message from the run.
static void requireMachO(const std::string &program) {
  struct stat st;

  if (stat(program.c_str(), &st) != 0 || !S_ISREG(st.st_mode) ||
      access(program.c_str(), R_OK) != 0 || isMachO(program)) {
    return;
  }

  const color::Style style;
  fprintf(stderr, "%s %s: not a Mach-O binary\n",
          style.error("macho-run:").c_str(), program.c_str());
  exit(EXIT_BAD_IMAGE);
}

// The options that take a value, as the next argument or after '='.
static const char *const ValueOpts[] = {
    "--cpu",        "--timeout", "--max-insns",     "--env",
    "--stack-mb",   "--lib-dir", "--slice",         "--slice-us",
    "--arch",       "--gdb",     "--terminal-fd",   "--child",
    "--old-helper", "--argv0",   "--runtimes-noted"};

static const char *usage =
    "usage: macho-run [-h] [--version] [--arch ARCH] [--cpu CPU] [--timeout "
    "TIMEOUT] [--max-insns MAX_INSNS] [--env ENV] [--clean-env] "
    "[--check-align]\n"
    "                   [--stack-mb STACK_MB] [--lib-dir DIR] [--slice N] "
    "[--slice-us US] [--trace[=FILE]] [--fixed-clock] [--gdb PORT]\n"
    "                   [--no-ptrauth]\n"
    "                   [--native | --unicorn] [--green-threads]\n"
    "                   program ...\n";

// Prints the usage text and 'msg' and exits with 2.
[[noreturn]] static void usageError(const std::string &msg) {
  fputs(usage, stderr);
  const color::Style style;
  fprintf(stderr, "%s %s\n", style.error("macho-run: error:").c_str(),
          style.markup(msg).c_str());
  exit(2);
}

// The value 'v' of the option 'opt' as a number; a usage error if it is none.
static double toDouble(const std::string &opt, const std::string &v) {
  char *e;
  double x = strtod(v.c_str(), &e);

  if (v.empty() || *e)
    usageError("argument " + opt + ": invalid float value: '" + v + "'");

  return x;
}

static long long toInt(const std::string &opt, const std::string &v) {
  char *e;
  long long x = strtoll(v.c_str(), &e, 10);

  if (v.empty() || *e)
    usageError("argument " + opt + ": invalid int value: '" + v + "'");

  return x;
}

// MACHO_RUN_OS_VERSION=MAJOR[.MINOR[.PATCH]]: the macOS version that macOS
// programs see. Empty is like unset.
static void readOsVersion(Options &o) {
  const char *text = getenv("MACHO_RUN_OS_VERSION");

  if (!text || !*text)
    return;

  unsigned part[3] = {0, 0, 0};
  const char *p = text;
  int n = 0;
  bool bad = false;

  while (!bad) {
    size_t digits = strspn(p, "0123456789");

    bad = digits < 1 || digits > 2;

    if (bad)
      break;

    part[n++] = (unsigned)strtoul(p, nullptr, 10);
    p += digits;

    if (!*p)
      break;

    bad = *p++ != '.' || n == 3;
  }

  if (bad || part[0] < 10) {
    usageError(std::string("MACHO_RUN_OS_VERSION: invalid macOS version '") +
               text +
               "' (expected MAJOR[.MINOR[.PATCH]] such as 15.5 or 26.1: MAJOR "
               "10 to 99, MINOR and PATCH 0 to 99)");
  }

  o.osVersion = part[0] * 10000 + part[1] * 100 + part[2];
  o.osVersionText = text;
}

// MACHO_RUN_QUIET=1: no line about Unicorn, no warning about the CPU or a
// missing runtime.
static void readQuiet(Options &o) {
  const char *text = getenv("MACHO_RUN_QUIET");

  if (text && !strcmp(text, "1")) {
    o.quiet = o.unicornNoted = o.dynarmicNoted = o.cpuWarned = true;
    o.runtimesNoted = "*";
  }
}

// The environment of the loader, without the variables that --env sets, then
// those.
static void addHostEnv(Options &o) {
  std::vector<std::string> merged;

  for (char **e = environ; *e; e++) {
    std::string name(*e, strcspn(*e, "="));
    bool replaced = false;

    for (const std::string &v : o.env) {
      replaced = replaced || (v.size() > name.size() &&
                              v.compare(0, name.size(), name) == 0 &&
                              v[name.size()] == '=');
    }

    if (!replaced)
      merged.push_back(*e);
  }

  merged.insert(merged.end(), o.env.begin(), o.env.end());
  o.env = merged;
}

#if HAVE_DYNARMIC
// MACHO_RUN_CODE_CACHE=0: no cache of translations.
// MACHO_RUN_CODE_CACHE_DIR=<directory> (default macho-run in $XDG_CACHE_HOME or
// ~/.cache) and MACHO_RUN_CODE_CACHE_SIZE=<MB>.
static void readCodeCache(Options &o) {
  const char *on = getenv("MACHO_RUN_CODE_CACHE");
  const char *dir = getenv("MACHO_RUN_CODE_CACHE_DIR");
  const char *xdg = getenv("XDG_CACHE_HOME");
  const char *home = getenv("HOME");

  if (on && !strcmp(on, "0"))
    return;

  if (dir && *dir)
    o.codeCacheDir = abspath(dir);
  else if (xdg && *xdg == '/')
    o.codeCacheDir = std::string(xdg) + "/macho-run";
  else if (home && *home == '/')
    o.codeCacheDir = std::string(home) + "/.cache/macho-run";

  if (const char *size = getenv("MACHO_RUN_CODE_CACHE_SIZE")) {
    o.codeCacheSize =
        (uint64_t)std::max(0ll, toInt("MACHO_RUN_CODE_CACHE_SIZE", size));
  }
}
#endif

// The kernel starts the interpreter of a binfmt_misc entry with the flags P and
// O (tools/binfmt.sh) as
//   macho-binfmt PATH ARGV0 ARG...
// and, with O, the opened program as the descriptor AT_EXECFD of the auxiliary
// vector. The program runs like one that macho-run starts without options: no
// time limit (MACHO_RUN_UNICORN=1 is --unicorn).
static Options parseBinfmtOptions(int argc, char **argv) {
  // The kernel passes at least two arguments.
  if (argc == 2 && !strcmp(argv[1], "--version")) {
    printVersion();
    exit(0);
  }

#ifdef __linux__
  Options o;

  if (argc < 3) {
    usageError("macho-binfmt: started by the kernel as: macho-binfmt PATH "
               "ARGV0 ARG... (see tools/binfmt.sh)");
  }

  o.program = argv[1];
  o.argv0 = argv[2];
  o.binfmt = true;
  readOsVersion(o);
#if HAVE_DYNARMIC
  readCodeCache(o);
#endif

  for (int i = 3; i < argc; i++)
    o.args.push_back(argv[i]);

  addHostEnv(o);
  readQuiet(o);

  unsigned long fd = getauxval(AT_EXECFD);

  if (fd > 0) {
    o.execFd = loaderFd((int)fd);
    // the program and the programs it starts do not inherit it
    fcntl(o.execFd, F_SETFD, FD_CLOEXEC);
    useOpenedProgram(o.program, o.execFd);
  }

  const char *uni = getenv("MACHO_RUN_UNICORN");
  o.unicornForced = uni && !strcmp(uni, "1");
  selectMode(o, nullptr);
  return o;
#else
  (void)argc;
  (void)argv;
  usageError(
      "macho-binfmt: not supported on macOS (binfmt_misc is a Linux feature)");
#endif
}

Options parseOptions(int argc, char **argv) {
  Options o;
  bool cleanEnv = false;
  bool argv0Given = false;
  const char *unicornOption = nullptr;
  int i = 1;
  const char *name = strrchr(argv[0], '/');

  if (strcmp(name ? name + 1 : argv[0], "macho-binfmt") == 0)
    return parseBinfmtOptions(argc, argv);

  readOsVersion(o);
#if HAVE_DYNARMIC
  readCodeCache(o);
#endif
  readQuiet(o);
  const char *fixed = getenv("MACHO_RUN_FIXED_CLOCK");

  if (fixed && !strcmp(fixed, "1"))
    o.fixedClock = true;

  for (; i < argc; i++) {
    std::string a = argv[i];

    if (a == "--") {
      i++;
      break;
    }

    if (a.empty() || a[0] != '-' || a == "-")
      break;

    if (a == "-h" || a == "--help") {
      fputs(usage, stdout);
      exit(0);
    }

    if (a == "--version") {
      printVersion();
      exit(0);
    }

    // 'a' is the option, 'val' its value.
    std::string val;
    bool hasVal = false;
    size_t eq = a.find('=');

    if (a.compare(0, 2, "--") == 0 && eq != std::string::npos) {
      val = a.substr(eq + 1);
      a = a.substr(0, eq);
      hasVal = true;
    }

    bool takes = false;

    for (const char *v : ValueOpts)
      if (a == v)
        takes = true;

    if (takes && !hasVal) {
      if (i + 1 >= argc)
        usageError("argument " + a + ": expected one argument");

      val = argv[++i];
    }

    // The first of these decides the message of selectMode().
    static const char *const UnicornOpts[] = {"--gdb", "--check-align", "--cpu",
                                              "--max-insns", "--slice"};

    for (const char *u : UnicornOpts)
      if (!unicornOption && a == u)
        unicornOption = u;

    if (a == "--arch") {
      if (!archCpuModel(val)) {
        usageError("argument --arch: invalid choice: '" + val +
                   "' (armv6, armv7, armv7s, armv7k, arm64, arm64e, arm64_32, "
                   "x86_64, x86_64h, i386)");
      }

      o.arch = val;
    } else if (a == "--cpu") {
      bool ok = findCpuModel(val) != nullptr;

      if (!ok)
        usageError("argument --cpu: invalid choice: '" + val + "'");

      o.cpu = val;
      o.cpuGiven = true;
    } else if (a == "--timeout") {
      o.timeout = toDouble(a, val);
    } else if (a == "--gdb") {
      long long p = toInt(a, val);

      if (p < 0 || p > 65535)
        usageError("argument --gdb: invalid port: '" + val + "'");

      o.gdbPort = (int)p;
    } else if (a == "--max-insns") {
      o.maxInsns = (uint64_t)toInt(a, val);
    } else if (a == "--env") {
      o.env.push_back(val);
    } else if (a == "--clean-env") {
      if (hasVal)
        usageError("argument --clean-env: expected no value");

      cleanEnv = true;
    } else if (a == "--stack-mb") {
      o.stackMb = (int)toInt(a, val);
    } else if (a == "--lib-dir") {
      o.libDir.push_back(val);
    } else if (a == "--slice") {
      o.slice = (int)toInt(a, val);
    } else if (a == "--slice-us") {
      o.sliceUs = (int)toInt(a, val);
    } else if (a == "--check-align") {
      o.checkAlign = true;
    } else if (a == "--trace") {
      if (hasVal && val.empty())
        usageError("argument --trace: expected a file name");

      o.trace = true;
      o.traceFile = val;
    } else if (a == "--unicorn") {
      if (hasVal)
        usageError("argument --unicorn: expected no value");

      o.unicornForced = true;
    } else if (a == "--dynarmic") {
      // not in the usage text: see Options::dynarmic
      if (hasVal)
        usageError("argument --dynarmic: expected no value");

#if !HAVE_DYNARMIC
      usageError(
          "argument --dynarmic: this macho-run was built without dynarmic");
#endif
      o.dynarmic = o.dynarmicForced = true;
#if HAVE_DYNARMIC
    } else if (a == "--dynarmic-noted") {
      // not in the usage text: see Options::dynarmicNoted
      o.dynarmicNoted = true;
    } else if (a == "--quiet-run") {
      // not in the usage text: see Options::quiet
      o.quiet = true;
    } else if (a == "--binfmt-started") {
      // not in the usage text: see Options::binfmt
      o.binfmt = true;
    } else if (a == "--code-cache") {
      // not in the usage text: see Options::codeCacheDir
      const size_t colon = std::min(val.find(':'), val.size() - 1);
      o.codeCacheSize = (uint64_t)toInt(a, val.substr(0, colon));
      o.codeCacheDir = val.substr(colon + 1);
#endif
    } else if (a == "--fixed-clock") {
      if (hasVal)
        usageError("argument --fixed-clock: expected no value");

      o.fixedClock = true;
    } else if (a == "--no-ptrauth") {
      if (hasVal)
        usageError("argument --no-ptrauth: expected no value");

      o.ptrauth = false;
    } else if (a == "--ptrauth-noted") {
      // not in the usage text: see Options::ptrauthNoted
      o.ptrauthNoted = true;
    } else if (a == "--runtimes-noted") {
      // not in the usage text: see Options::runtimesNoted
      o.runtimesNoted = val;
    } else if (a == "--unicorn-noted") {
      // not in the usage text: see Options::unicornNoted
      o.unicornNoted = true;
    } else if (a == "--cpu-warned") {
      // not in the usage text: see Options::cpuWarned
      o.cpuWarned = true;
    } else if (a == "--guest-child") {
      // not in the usage text: see Options::guestChild
      o.guestChild = true;
    } else if (a == "--terminal-fd") {
      // not in the usage text: see Options::terminalFd
      o.terminalFd = (int)toInt(a, val);
    } else if (a == "--child") { // not in the usage text: see Options::children
      o.children.push_back((int)toInt(a, val));
    } else if (a == "--old-helper") {
      // not in the usage text: see Options::oldHelper
      o.oldHelper = (int)toInt(a, val);
    } else if (a == "--argv0") { // not in the usage text: see Options::argv0
      o.argv0 = val;
      argv0Given = true;
    } else if (a == "--green-threads") {
      if (hasVal)
        usageError("argument --green-threads: expected no value");

      o.greenThreads = true;
    } else if (a == "--native") {
#ifndef __linux__
      usageError("argument --native: the native mode needs a Linux host");
#endif
      o.nativeForced = true;
    } else {
      usageError("unrecognized arguments: " + a);
    }
  }

  if (o.unicornForced && o.nativeForced)
    usageError("--unicorn and --native are mutually exclusive");

  if (o.dynarmic && (o.unicornForced || o.nativeForced))
    usageError("--dynarmic, --unicorn and --native are mutually exclusive");

  // --slice works with both emulators.
  if (o.dynarmic &&
      (o.gdbPort >= 0 || o.checkAlign || o.cpuGiven || o.maxInsns)) {
    usageError(std::string(o.gdbPort >= 0 ? "--gdb"
                           : o.checkAlign ? "--check-align"
                           : o.cpuGiven   ? "--cpu"
                                          : "--max-insns") +
               " needs Unicorn: it does not work with --dynarmic");
  }

  if (o.gdbPort >= 0 && o.nativeForced)
    usageError("--gdb needs Unicorn: it does not work with --native");

  if (i >= argc)
    usageError("the following arguments are required: program");

  o.program = argv[i++];

  if (!argv0Given)
    o.argv0 = o.program;

  for (; i < argc; i++)
    o.args.push_back(argv[i]);

  if (!cleanEnv)
    addHostEnv(o);

  useInterpreter(o);
  requireMachO(o.program);
  selectMode(o, unicornOption);
  return o;
}
