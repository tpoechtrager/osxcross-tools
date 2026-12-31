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

#include "driver/mode.h"
#include "cpu/cpu.h"
#include "cpu/host-features.h"
#include "guest/arch.h"
#include "macho/macho.h"
#include "support/color.h"
#include <cstring>
#include <sys/utsname.h>
#if HAVE_DYNARMIC
#include "support/path.h"
#include <set>
#include <sys/stat.h>
#endif

#ifdef __linux__
// The slice of the program that the native mode would run; empty if the file
// has none that the host runs.
static Bytes nativeSlice(const Options &o) {
  Bytes d;

  if (!o.arch.empty()) {
    d = readArchImage(o.program, o.arch);
  } else {
    const CpuModel *model = findCpuModel(defaultCpu(o.program, true));

    if (model) {
      d = readImage(o.program, model->subtype, model->kind == ARCH_ARM64,
                    model->kind == ARCH_X86_64, model->kind == ARCH_I386,
                    nativeHostRunsHaswell());
    }
  }

  if (d.size() < 12)
    return Bytes();

  ArchKind arch;

  switch (get<uint32_t>(d, 4)) {
  case CpuTypeX64:
    arch = ARCH_X86_64;
    break;
  case CpuTypeI386:
    arch = ARCH_I386;
    break;
  case CpuTypeArm64:
    arch = ARCH_ARM64;
    break;
  case CpuTypeArm64Ilp32:
    arch = ARCH_ARM64_32;
    break;
  case CpuTypeArm:
    arch = ARCH_ARM32;
    break;
  default:
    return Bytes();
  }

  return nativeHostRuns(arch) ? d : Bytes();
}

// Why D, the native slice of the program, cannot run natively, as far as this
// is known before the start; "" if it can. HINT: what would make it run.
static std::string whyNotNative(const Bytes &d, std::string &hint) {
  const std::string arch = sliceArch(d);

  if (get<uint32_t>(d, 4) == CpuTypeArm && !hostHasAarch32())
    return arch + " program, but this CPU has no AArch32";

  if (imageIsArm64e(d) && !hostHasPauth())
    return arch + " program, but this CPU has no pointer authentication";

  const uint64_t lowest = fixedLowest(d);

  if (lowest < hostLowestAddress()) {
    hint = " Set vm.mmap_min_addr=4096 or link with -pagezero_size 0x10000 to "
           "run natively.";
    return fmt("segment at 0x%llx is below vm.mmap_min_addr (%llu)",
               (unsigned long long)lowest,
               (unsigned long long)hostLowestAddress());
  }

  const uint32_t cpu = get<uint32_t>(d, 4);
  const uint64_t highest = fixedHighest(d);

  if ((cpu == CpuTypeI386 || cpu == CpuTypeArm) && highest > Helper32Base) {
    return fmt("a segment ends at 0x%llx, above the 0x%llx that the native "
               "mode has for 32-bit programs",
               (unsigned long long)highest, (unsigned long long)Helper32Base);
  }

  return "";
}
#endif

// The slice that runs under Unicorn, for the message; "" if the file has none.
static std::string unicornArch(const Options &o) {
  const CpuModel *model =
      findCpuModel(o.cpu.empty() ? defaultCpu(o.program) : o.cpu);

  if (!o.arch.empty())
    return sliceArch(readArchImage(o.program, o.arch));

  if (!model)
    return "";

  const Bytes d =
      readImage(o.program, model->subtype, model->kind == ARCH_ARM64,
                model->kind == ARCH_X86_64, model->kind == ARCH_I386);
  return d.size() >= 12 ? sliceArch(d) : "";
}

#if HAVE_DYNARMIC
// What the load commands of an image say about it: whether it has
// AddressSanitizer, LeakSanitizer or ThreadSanitizer, and what else it loads.
struct LoadedParts {
  bool sanitizer = false;
  std::vector<std::string> dylibs, rpaths;
};

static LoadedParts loadedParts(const Bytes &d) {
  LoadedParts parts;
  LoadCommands commands(d, 32);
  uint32_t cmd;
  uint64_t o;

  while (commands.next(cmd, o)) {
    if (cmd == LC_LOAD_DYLIB || cmd == LC_LOAD_WEAK_DYLIB ||
        cmd == LC_REEXPORT_DYLIB || cmd == LC_LOAD_UPWARD_DYLIB) {
      const std::string name = cstrAt(d, o + get<uint32_t>(d, o + 8));
      const std::string leaf = name.substr(name.rfind('/') + 1);

      // The runtimes of Clang and of GCC.
      for (const char *runtime :
           {"libclang_rt.asan", "libclang_rt.lsan", "libclang_rt.tsan",
            "libasan", "liblsan", "libtsan"}) {
        parts.sanitizer =
            parts.sanitizer || leaf.compare(0, strlen(runtime), runtime) == 0;
      }

      parts.dylibs.push_back(name);
    } else if (cmd == LC_RPATH) {
      parts.rpaths.push_back(cstrAt(d, o + get<uint32_t>(d, o + 8)));
    } else if (cmd == LC_SYMTAB) {
      // a runtime that is linked statically, or one with another name
      const uint32_t symoff = get<uint32_t>(d, o + 8),
                     nsyms = get<uint32_t>(d, o + 12),
                     stroff = get<uint32_t>(d, o + 16);

      for (uint32_t k = 0; k < nsyms && !parts.sanitizer; k++) {
        const std::string symbol =
            cstrAt(d, stroff + (uint64_t)get<uint32_t>(d, symoff + 16ull * k));
        parts.sanitizer = symbol == "___asan_init" ||
                          symbol == "___lsan_init" || symbol == "___tsan_init";
      }
    }
  }

  return parts;
}

// Whether the arm64 program D has AddressSanitizer, LeakSanitizer or
// ThreadSanitizer, or a dylib that is loaded with it at the start has. They map
// memory above that of dynarmic. The dylibs are looked for as in
// DynLoader::candidates(), without the fallback directories and the system
// libraries. A file that cannot be read counts as none: the run reports it.
static bool usesSanitizerMemory(const Options &o, const Bytes &d) {
  struct Pending {
    std::string path;
    Bytes image;
    // expanded, of the images that loaded this one
    std::vector<std::string> rpaths;
  };

  std::vector<std::string> libraryPath;

  for (const std::string &e : o.env) {
    if (e.compare(0, 18, "DYLD_LIBRARY_PATH=") == 0) {
      size_t i = 18;

      while (i < e.size()) {
        const size_t j = std::min(e.find(':', i), e.size());

        if (j > i)
          libraryPath.push_back(e.substr(i, j - i));

        i = j + 1;
      }
    }
  }

  std::vector<Pending> todo = {{o.program, d, {}}};
  std::set<std::string> seen;

  for (size_t n = 0; n < todo.size(); n++) {
    const Pending image = todo[n];
    LoadedParts parts;

    try {
      parts = loadedParts(image.image);
    } catch (Fail &) {
      continue;
    }

    if (parts.sanitizer)
      return true;

    auto expand = [&](const std::string &p) {
      if (p.compare(0, 12, "@loader_path") == 0)
        return dirnameOf(realPath(image.path)) + p.substr(12);

      if (p.compare(0, 16, "@executable_path") == 0)
        return dirnameOf(realPath(o.program)) + p.substr(16);

      return p;
    };
    std::vector<std::string> rpaths;

    for (const std::string &r : parts.rpaths)
      rpaths.push_back(expand(r));

    rpaths.insert(rpaths.end(), image.rpaths.begin(), image.rpaths.end());

    for (const std::string &name : parts.dylibs) {
      if (name.compare(0, 9, "/usr/lib/") == 0 ||
          name.compare(0, 16, "/System/Library/") == 0) {
        continue;
      }

      const std::string leaf = name.substr(name.rfind('/') + 1);
      std::vector<std::string> candidates;

      for (const std::string &dir : libraryPath)
        candidates.push_back(joinPath(dir, leaf));

      if (name.compare(0, 7, "@rpath/") == 0)
        for (const std::string &r : rpaths)
          candidates.push_back(joinPath(r, name.substr(7)));
      else
        candidates.push_back(expand(name));

      for (const std::string &dir : o.libDir)
        candidates.push_back(joinPath(dir, leaf));

      for (const std::string &c : candidates) {
        struct stat st;

        if (stat(c.c_str(), &st) != 0 || !S_ISREG(st.st_mode))
          continue;

        if (seen.insert(c).second) {
          try {
            Bytes dylib = readDylibImage(c, CpuTypeArm64, 0, 0);

            if (imageIs64(dylib))
              todo.push_back({c, dylib, rpaths});
          } catch (Fail &) {
          }
        }

        break;
      }
    }
  }

  return false;
}

// Whether dynarmic can run the slice that would otherwise run under Unicorn:
// arm64, arm64e or arm64_32, without an option or a feature that dynarmic
// lacks.
static bool dynarmicRuns(const Options &o) {
  if (o.gdbPort >= 0 || o.checkAlign || o.cpuGiven || o.maxInsns)
    return false;

  const CpuModel *model = findCpuModel(o.cpu);

  if (!model)
    return false;

  const Bytes d =
      !o.arch.empty()
          ? readArchImage(o.program, o.arch)
          : readImage(o.program, model->subtype, model->kind == ARCH_ARM64,
                      model->kind == ARCH_X86_64, model->kind == ARCH_I386);

  // All memory of an arm64_32 program is below 4 GB, also that of the
  // sanitizers.
  const bool fits =
      imageIsA32(d) || (imageIs64(d) && fixedHighest(d) <= DynarmicMemoryEnd &&
                        !usesSanitizerMemory(o, d));

  return fits && dynarmicCanReserve();
}

std::string dynarmicHint(const Options &o, const char *lead) {
  const color::Style style;

  return std::string(lead) + " dynarmic " + dynarmicCommit().substr(0, 8) +
         " (experimental). If it crashes or gives wrong results, try " +
         style.option(o.binfmt ? "MACHO_RUN_UNICORN=1" : "--unicorn") + ".";
}
#endif

void selectMode(Options &o, const char *option) {
  std::string reason, hint;

  if (o.nativeForced) {
    o.native = true;
  } else if (!o.unicornForced && !o.dynarmic) {
    // A file that cannot be read or has no slice gets no message: the run
    // reports the error.
    try {
#ifdef __linux__
      const Bytes d = nativeSlice(o);

      if (!d.empty()) {
        reason = whyNotNative(d, hint);

        if (reason.empty() && option)
          reason = std::string(option) + " needs Unicorn";

        o.native = reason.empty();
      } else {
        const std::string arch = unicornArch(o);

        if (!arch.empty()) {
          utsname u;
          uname(&u);
          const bool an = strchr("aeiox", u.machine[0]) != nullptr;

          // The host may well run it natively: a 64-bit kernel with a 32-bit
          // macho-run.
          if (sizeof(void *) == 4 &&
              (arch.find("x86_64") == 0 || arch.find("arm64") == 0)) {
            reason = arch + " program, but this macho-run is 32-bit";
          } else {
            reason = arch + " program on " + (an ? "an " : "a ") + u.machine +
                     " host";
          }
        }
      }
#else
      (void)option;

      if (!unicornArch(o).empty())
        reason = "only Linux hosts have a native mode";
#endif
    } catch (Fail &) {
      reason.clear();
    }
  }

  if (o.cpu.empty()) {
    const char *model = o.arch.empty() ? nullptr : archCpuModel(o.arch);
    o.cpu = model ? model : defaultCpu(o.program, o.native);
  }

  bool dynarmicChosen = false;
#if HAVE_DYNARMIC
  if (!reason.empty() && !o.native) {
    try {
      dynarmicChosen = dynarmicRuns(o);
    } catch (Fail &) {
    }

    o.dynarmic = dynarmicChosen;

    // A universal binary whose arm64 slice runs only because of an option, such
    // as --slice.
    if (dynarmicChosen && option &&
        reason == std::string(option) + " needs Unicorn") {
      reason = std::string(option) + " needs an emulator";
    }
  }

  if (dynarmicChosen && !o.dynarmicNoted) {
    const color::Style style;
    fprintf(stderr, "%s %s: %s%s\n", style.note("macho-run:").c_str(),
            style.strong(reason).c_str(), dynarmicHint(o, "running in").c_str(),
            style.markup(hint).c_str());
    o.dynarmicNoted = true;
  }
#endif

  if (!reason.empty() && !dynarmicChosen && !o.unicornNoted) {
    const color::Style style;
    fprintf(stderr, "%s %s: running in Unicorn (much slower).%s\n",
            style.note("macho-run:").c_str(), style.strong(reason).c_str(),
            style.markup(hint).c_str());
  }

  // Children of a program that runs under Unicorn do not repeat the message.
  o.unicornNoted = o.unicornNoted || (!o.native && !dynarmicChosen);
}
