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

#include "macho/file.h"
#include "macho/load.h"
#include "macho/platform.h"
#include "macho/static-pointers.h"
#include "../../macho-runtime/include/mrun-interface.h"
#include "../../macho-runtime/include/mrun-sysinfo.h"
#include "core/machine.h"
#include "core/runtime-choice.h"
#include "core/scheduler.h"
#include "cpu/host-features.h"
#include "support/color.h"
#include "support/directories.h"
#include "support/interface.h"
#include "support/path.h"
#include "syscalls/syscalls.h"
#include "syscalls/system/system-version.h"
#include <climits>
#include <cstdlib>
#include <sys/stat.h>

static bool contains(const Bytes &d, const char *s, size_t n) {
  return memmem(d.data(), d.size(), s, n) != nullptr;
}

// The runtime with signed pointers, for programs whose signatures are checked.
// It exists for macOS only.
static const char Arm64eRuntime[] = "arm64e-macos";

// The directory in build/macho-runtime/ for IMAGE. When it is that of another
// platform, *MISSING gets the one that the program needs.
static std::string runtimeVariant(const Bytes &image, const ArchInfo &arch,
                                  std::string *missing = nullptr) {
  if (arch.wide)
    return systemDir64(image, arch.name, missing);

  if (arch.kind == ARCH_ARM64_32)
    return arch.name;

  // macOS is the only platform of i386 with a runtime
  if (arch.kind == ARCH_I386) {
    if (missing && forSimulatorOrDevice(image))
      *missing = "i386-ios-sim";

    return "i386-macos";
  }

  // ARM32 encodes the ABI in the low 24 bits of cpusubtype.
  switch (get<uint32_t>(image, 8) & 0xffffff) {
  case ARM_V6:
    return "armv6";
  case ARM_V7S:
    return "armv7s";
  case ARM_V7K:
    return "armv7k";
  default:
    return "armv7";
  }
}

// The address of the mach header of an image loaded at its linked address: that
// of its __TEXT segment.
static uint64_t textAddress(const Bytes &d) {
  for (const SegInfo &seg : machoSegments(d))
    if (seg.name == "__TEXT")
      return seg.vmaddr;

  return 0;
}

// The comm page that xnu maps into every x86_64 process
// (osfmk/i386/cpu_capabilities.h). Apple's tools read the CPU capabilities from
// it (the ld of the Command Line Tools tests the translation bit before it
// replaces the output). Only the signature, the version and the capabilities
// are filled in; bit 62 (running under Rosetta) stays clear.
static void mapCommPage(Memory &m) {
  const uint64_t base = 0x7fffffe00000ull;
  const uint64_t caps = 0x1 | 0x2 | 0x4 | 0x8 | 0x20 | 0x80 | 0x100 | 0x200 |
                        0x400 | 0x800 | (1ull << 16);
  uint8_t page[0x40] = {};

  memcpy(page, "commpage 64-bit", 15);
  memcpy(page + 0x10, &caps, sizeof(caps));
  page[0x1e] = 14;
  memcpy(page + 0x20, &caps, 4);
  m.mmapOrDie(base, 0x2000, MEM_R);
  m.mustWrite(base, page, sizeof(page));
}

// VARIANT serves the program instead of the runtime MISSING: say so once, not
// again for the programs that it starts. Returns the reason for the message
// about undefined symbols.
static std::string noteRuntime(Options &args, const std::string &missing,
                               const std::string &variant) {
  // There is no i386 runtime other than that of macOS, so nothing to build.
  const bool buildable = missing != "i386-ios-sim";
  const std::string instead = variant + " (" + runtimePlatform(variant) + ")";
  const std::string note = buildable ? "the runtime " + missing + " is missing"
                                     : "there is no runtime " + missing;
  const std::string entry = "," + missing + ",";

  if (args.runtimesNoted != "*" &&
      args.runtimesNoted.find(entry) == std::string::npos) {
    const color::Style style;
    fprintf(stderr, "%s %s, using %s instead\n",
            style.warning("macho-run: warning:").c_str(), note.c_str(),
            instead.c_str());

    if (buildable) {
      fprintf(stderr, "%s %s\n", style.note("macho-run:").c_str(),
              runtimeRemedy(missing).c_str());
    }

    args.runtimesNoted += entry;
  }

  return note + (buildable ? "; " + runtimeRemedy(missing) : "");
}

// The arm64e program runs without pointer authentication: say so once, not
// again for the programs that it starts.
void Machine::notePtrauth(const std::string &reason) {
  if (!args.ptrauthNoted) {
    const color::Style style;
    fprintf(stderr,
            "%s pointer authentication is not performed for this arm64e "
            "program (%s)\n",
            style.warning("macho-run:").c_str(), style.markup(reason).c_str());
    args.ptrauthNoted = true;
  }
}

// Whether the signatures of the arm64e program IMAGE can be checked, before any
// of it is loaded; if not, REASON says why.
bool Machine::checkPointers(const Bytes &image, std::string &reason) {
  struct stat st;

  if (args.native) {
    reason = "native mode";
  } else if (!args.ptrauth) {
    reason = "--no-ptrauth";
  } else if (isDynamic(image) && !forMacOS(image)) {
    reason = "only programs for macOS have a runtime for it";
  } else if (isDynamic(image) &&
             stat((runtimeDir + "/" + Arm64eRuntime + "/libsystem").c_str(),
                  &st) != 0) {
    reason = std::string("no runtime ") + Arm64eRuntime + "; " +
             runtimeRemedy(Arm64eRuntime);
  } else if (!isDynamic(image) && !hasStaticPointers(image)) {
    reason = "static image without __thread_starts";
  } else {
    return true;
  }

  return false;
}

uint64_t Machine::prepareProgram(const Bytes &d, const CpuModel &model) {
  const Options &a = args;
  Memory &m = mem();
  bool dyn = isDynamic(d);
  SymMap syms;
  Bytes ld;
  uint64_t entry, mainAddr = 0;

  calls->addressSpace().deviceLayout =
      ai->wide && !ai->x86 && forEmbeddedDevice(d);
  info.cpuType = get<uint32_t>(d, 4);
  info.cpuSubtype = get<uint32_t>(d, 8);

  std::string reason;
  bool checked = arm64e() && checkPointers(d, reason);

  // All images are mapped, and none is bound: the pointers can be signed or
  // not.
  auto startPtrauth = [&] {
    if (!arm64e())
      return;

    if (checked && !backend->enablePtrauth()) {
      checked = false;
      reason = "this Unicorn does not support it";
    }

    if (!checked) {
      backend->disablePtrauth();
      notePtrauth(reason);
    }
  };

  if (forMacOS(d)) {
    provideSystemVersion(a.osVersion ? a.osVersion : MRUN_MACOS_VERSION);
    provideFrameworksDirectory(runtimeDir + "/" +
                               runtimeVariant(d, *ai, nullptr));
  }

  // _NSGetExecutablePath: the path of the launch behind the current directory,
  // with symbolic links and "..".
  info.executablePath =
      a.program.compare(0, 2, "./") == 0 ? a.program.substr(2) : a.program;

  if (info.executablePath.empty() || info.executablePath[0] != '/') {
    char cwd[PATH_MAX];
    info.executablePath =
        joinPath(getcwd(cwd, sizeof cwd) ? cwd : "/", info.executablePath);
  }

  if (dyn) {
    // No dyld and no libSystem: the C library of macho-runtime is loaded as a
    // static image and the imports of the program (and of its dylibs) are bound
    // to its symbols.
    std::string missing;
    const std::string variant =
        checked ? Arm64eRuntime : runtimeVariant(d, *ai, &missing);
    const std::string lib = runtimeDir + "/" + variant + "/libsystem";

    try {
      ld = readImage(lib, ARM_V7, false);
    } catch (Fail &) {
      // Without the fallback either, the runtime to build is that of the
      // program's platform.
      const std::string wanted =
          missing.empty() || missing == "i386-ios-sim" ? variant : missing;
      throw Fail(EXIT_BAD_IMAGE, "cannot read " + lib + ": the runtime " +
                                     wanted + " is missing; " +
                                     runtimeRemedy(wanted));
    }

    const std::string runtimeNote =
        missing.empty() ? "" : noteRuntime(args, missing, variant);

    entry = loadMacho(m, ld, lib, ai->wide ? 64 : 32);
    info.libPath = lib;
    info.libHeader = textAddress(ld);
    syms = ai->reg64 || ai->x86 ? machoSymbols(ld) : machoSymbols32(ld);

    const auto number = syms.find("_mrun_interface");
    struct mrun_interface iface;
    const bool numbered =
        number != syms.end() && m.read(number->second, &iface, sizeof iface);
    checkInterface(lib, numbered ? (long long)iface.number : -1, "runtime",
                   "make rt-all");

    dyld.reset(new DynLoader(m, syms, *ai, model, a.libDir,
                             runtimeDir + "/" + variant));
    dyld->setEnvironment(a.env);
    dyld->setMissingRuntime(runtimeNote);
    dyld->preferHaswell(a.native && nativeHostRunsHaswell());

    if (checked)
      dyld->setFallbackDir(runtimeDir + "/" + runtimeVariant(d, *ai));

    dyld->load(d, a.program);

    if (const Image *other = checked ? dyld->notArm64e() : nullptr) {
      checked = false;
      reason = other->path + " is an arm64 dylib";
    }

    startPtrauth();

    if (!arm64e() && ai->kind == ARCH_ARM64) {
      // An arm64 program with arm64e dylibs, which work with unsigned pointers.
      // The helper of --native can switch the keys off now but not later, when
      // the threads of the program run.
      const bool arm64eDylib = dyld->hasArm64eDylib(), known = a.cpu == "max";

      if (arm64eDylib && !a.native && !known) {
        throw Fail(EXIT_BAD_IMAGE,
                   a.program + ": has an arm64e dylib, --cpu " + a.cpu +
                       " has no pointer authentication: use --cpu max");
      }

      if (arm64eDylib)
        backend->disablePtrauth();

      dyld->allowArm64e(a.native ? arm64eDylib : known);
    }

    fixStaticPointers(m, ld, lib);
    mainAddr = dyld->bind();
    dyld->publish(ld, syms);
  } else {
    entry = loadImage(m, d, a.program);
    info.libPath = a.program;
    info.libHeader = textAddress(d);
    startPtrauth();
    fixStaticPointers(m, d, a.program);

    if (ai->reg64) {
      syms = machoSymbols(d);
      setTls(m, d, syms);
      setUnwind(m, d, syms, 0, realPath(a.program));

      if (!ai->x86)
        installProcessStubs(syms);
    } else if (contains(d, "_fork", 6) || contains(d, "_mrun_tls_info", 15)) {
      // 32-bit static images: the stubs of the ARM32 port; the thread-local
      // variables
      syms = ai->x86 ? machoSymbols(d) : machoSymbols32(d);

      if (contains(d, "_mrun_tls_info", 15))
        setTls(m, d, syms);

      if (!ai->x86 && contains(d, "_fork", 6))
        installProcessStubs(syms);
    }
  }

  std::vector<std::string> envp = a.env;
  std::vector<std::string> argv = {a.argv0};
  argv.insert(argv.end(), a.args.begin(), a.args.end());

  if (ai->x86 && ai->wide)
    mapCommPage(m);

  uint64_t sp = buildStack(argv, envp);
  backend->setReg(Reg::SP, sp);

  if (dyn) {
    // The low bit of the stack pointer is the flag for the start code of
    // x86_64: the helper process sets only the first two argument registers.
    backend->setReg(Reg::ARG0, sp | (dyld->startsLikeKernel ? 1 : 0));
    backend->setReg(Reg::ARG1, mainAddr);
  }

  backend->initState();

  sched->setup(dyn ? ld : d);

  return entry;
}
