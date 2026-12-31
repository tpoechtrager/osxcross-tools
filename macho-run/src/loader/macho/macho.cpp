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

#include <fcntl.h>
#include "macho/macho.h"
#include "support/own-descriptors.h"
#include <cstdio>
#include <set>
#include <sys/stat.h>

std::string machoRunDir;
std::string runtimeDir;

static std::string lcName(uint32_t cmd) {
  static const std::unordered_map<uint32_t, const char *> Names = {
      {LC_SEGMENT, "LC_SEGMENT"},
      {LC_SYMTAB, "LC_SYMTAB"},
      {LC_THREAD, "LC_THREAD"},
      {LC_UNIXTHREAD, "LC_UNIXTHREAD"},
      {LC_DYSYMTAB, "LC_DYSYMTAB"},
      {LC_LOAD_DYLIB, "LC_LOAD_DYLIB"},
      {LC_ID_DYLIB, "LC_ID_DYLIB"},
      {LC_LOAD_DYLINKER, "LC_LOAD_DYLINKER"},
      {LC_SEGMENT_64, "LC_SEGMENT_64"},
      {LC_UUID, "LC_UUID"},
      {LC_CODE_SIGNATURE, "LC_CODE_SIGNATURE"},
      {LC_SEGMENT_SPLIT_INFO, "LC_SEGMENT_SPLIT_INFO"},
      {LC_ENCRYPTION_INFO, "LC_ENCRYPTION_INFO"},
      {LC_DYLD_INFO, "LC_DYLD_INFO"},
      {LC_VERSION_MIN_MACOSX, "LC_VERSION_MIN_MACOSX"},
      {LC_VERSION_MIN_IPHONEOS, "LC_VERSION_MIN_IPHONEOS"},
      {LC_FUNCTION_STARTS, "LC_FUNCTION_STARTS"},
      {LC_DYLD_ENVIRONMENT, "LC_DYLD_ENVIRONMENT"},
      {LC_DATA_IN_CODE, "LC_DATA_IN_CODE"},
      {LC_SOURCE_VERSION, "LC_SOURCE_VERSION"},
      {LC_DYLIB_CODE_SIGN_DRS, "LC_DYLIB_CODE_SIGN_DRS"},
      {LC_ENCRYPTION_INFO_64, "LC_ENCRYPTION_INFO_64"},
      {LC_LINKER_OPTION, "LC_LINKER_OPTION"},
      {LC_LINKER_OPTIMIZATION_HINT, "LC_LINKER_OPTIMIZATION_HINT"},
      {LC_VERSION_MIN_TVOS, "LC_VERSION_MIN_TVOS"},
      {LC_VERSION_MIN_WATCHOS, "LC_VERSION_MIN_WATCHOS"},
      {LC_NOTE, "LC_NOTE"},
      {LC_BUILD_VERSION, "LC_BUILD_VERSION"},
      {LC_LOAD_WEAK_DYLIB, "LC_LOAD_WEAK_DYLIB"},
      {LC_RPATH, "LC_RPATH"},
      {LC_REEXPORT_DYLIB, "LC_REEXPORT_DYLIB"},
      {LC_DYLD_INFO_ONLY, "LC_DYLD_INFO_ONLY"},
      {LC_LOAD_UPWARD_DYLIB, "LC_LOAD_UPWARD_DYLIB"},
      {LC_MAIN, "LC_MAIN"},
      {LC_DYLD_EXPORTS_TRIE, "LC_DYLD_EXPORTS_TRIE"},
      {LC_DYLD_CHAINED_FIXUPS, "LC_DYLD_CHAINED_FIXUPS"}};
  auto it = Names.find(cmd);
  return it != Names.end() ? it->second : fmt("0x%x", cmd);
}

Fail unsupportedCmd(const std::string &path, uint32_t cmd) {
  return Fail(EXIT_BAD_IMAGE,
              path + ": load command " + lcName(cmd) + " is not supported");
}

bool isHarmlessCmd(uint32_t c) {
  switch (c) {
  case LC_SYMTAB:
  case LC_DYSYMTAB:
  case LC_UUID:
  case LC_VERSION_MIN_MACOSX:
  case LC_VERSION_MIN_IPHONEOS:
  case LC_VERSION_MIN_WATCHOS:
  case LC_FUNCTION_STARTS:
  case LC_DATA_IN_CODE:
  case LC_SOURCE_VERSION:
  case LC_BUILD_VERSION:
  case LC_ENCRYPTION_INFO_64:
  case LC_ENCRYPTION_INFO:
  case LC_RPATH:
  case LC_CODE_SIGNATURE:
    return true;
  }

  return false;
}

bool isDylibHarmlessCmd(uint32_t c) {
  if (isHarmlessCmd(c))
    return true;

  switch (c) {
  case LC_ID_DYLIB:
  case LC_DYLD_EXPORTS_TRIE:
  case LC_SEGMENT_SPLIT_INFO:
  case LC_DYLIB_CODE_SIGN_DRS:
  case LC_LINKER_OPTIMIZATION_HINT:
  case LC_VERSION_MIN_TVOS:
  case LC_NOTE:
  case LC_SUB_CLIENT:
  case LC_SUB_FRAMEWORK:
  case LC_SUB_UMBRELLA:
  case LC_SUB_LIBRARY:
    return true;
  }

  return false;
}

static std::string openedPath;
static int openedFd = -1;

void useOpenedProgram(const std::string &path, int fd) {
  openedPath = path;
  openedFd = fd;
}

// A copy of the descriptor of the opened program (at offset 0), or the file
// itself.
static int openRead(const std::string &path) {
  LoaderFdLimit raised; // dlopen of the program
  if (openedFd >= 0 && path == openedPath) {
    int fd = fcntl(openedFd, F_DUPFD_CLOEXEC, fdBase());

    if (fd >= 0 && lseek(fd, 0, SEEK_SET) == 0)
      return fd;

    if (fd >= 0)
      close(fd);
  }

  return loaderFd(open(path.c_str(), O_RDONLY | O_CLOEXEC));
}

static Bytes readFile(const std::string &path) {
  int fd = openRead(path);

  if (fd < 0)
    throw Fail(EXIT_BAD_IMAGE, "cannot read " + path + ": " + strerror(errno));

  struct stat st;
  Bytes d;

  if (fstat(fd, &st) == 0 && S_ISREG(st.st_mode) &&
      st.st_size > 0) { // map the file, private (nothing is read up front)
    auto fm = std::make_shared<FileMap>();
    fm->len = (size_t)st.st_size;
    fm->base = mmap(nullptr, fm->len, PROT_READ, MAP_PRIVATE, fd, 0);

    if (fm->base != MAP_FAILED) {
      fm->fd = fd;
      d = Bytes::view(fm, 0, fm->len);
    }
  }

  if (!d.mapped()) { // a pipe, or no mapping: read it
    FILE *f = fdopen(fd, "rb");
    uint8_t buf[65536];
    size_t n;

    while ((n = fread(buf, 1, sizeof buf, f)) > 0)
      d.insert(d.end(), buf, buf + n);

    int e = errno;
    bool err = ferror(f);
    fclose(f);

    if (err)
      throw Fail(EXIT_BAD_IMAGE, "cannot read " + path + ": " + strerror(e));
  }

  return d;
}

static bool isFat(const Bytes &d) {
  return d.size() >= 8 && d[0] == 0xca && d[1] == 0xfe && d[2] == 0xba &&
         d[3] == 0xbe;
}

static uint32_t be32(const Bytes &d, uint64_t o) {
  return d.size() >= o + 4 ? ((uint32_t)d[o] << 24 | d[o + 1] << 16 |
                              d[o + 2] << 8 | d[o + 3])
                           : 0u;
}

// Calls F(cputype, cpusubtype, slice) for each slice of the fat file D that
// lies inside the file.
template <class F> static void forEachSlice(const Bytes &d, F f) {
  uint32_t cnt = be32(d, 4);

  for (uint32_t k = 0; k < cnt; k++) {
    uint64_t o = 8 + 20 * (uint64_t)k;
    uint32_t ct = be32(d, o), st = be32(d, o + 4), off = be32(d, o + 8),
             size = be32(d, o + 12);

    if (off <= d.size() && size <= d.size() - off)
      f(ct, st, d.slice(off, size));
  }
}

struct ArchName {
  const char *name;
  uint32_t cpu, sub;
  const char *model; // the CPU model of --arch NAME without --cpu
};

static const ArchName ArchNames[] = {
    {"armv6", CpuTypeArm, ARM_V6, "1176"},
    {"armv7", CpuTypeArm, ARM_V7, "a8"},
    {"armv7s", CpuTypeArm, ARM_V7S, "a15"},
    {"armv7k", CpuTypeArm, ARM_V7K, "a7"},
    {"arm64", CpuTypeArm64, 0, "max"},
    {"arm64e", CpuTypeArm64, CpuSubtypeArm64e, "max"},
    {"arm64_32", CpuTypeArm64Ilp32, 1, "max"},
    {"x86_64", CpuTypeX64, 3, "haswell"},
    {"x86_64h", CpuTypeX64, 8, "haswell"},
    {"i386", CpuTypeI386, 3, "penryn"},
};

const char *archCpuModel(const std::string &name) {
  for (const auto &a : ArchNames)
    if (name == a.name)
      return a.model;

  return nullptr;
}

static std::string sliceName(uint32_t cpu, uint32_t sub) {
  sub &= 0xffffff;

  for (const auto &a : ArchNames)
    if (cpu == a.cpu && sub == a.sub)
      return a.name;

  return fmt("cputype 0x%x subtype %u", cpu, sub);
}

std::string sliceArch(const Bytes &d) {
  return sliceName(get<uint32_t>(d, 4), get<uint32_t>(d, 8));
}

std::string imageArchs(const std::string &path) {
  Bytes d = readFile(path);
  std::string s;

  if (isFat(d)) {
    forEachSlice(d, [&](uint32_t ct, uint32_t st, const Bytes &) {
      s += (s.empty() ? "" : ", ") + sliceName(ct, st);
    });
  } else if (d.size() >= 12 && (get<uint32_t>(d, 0) == MhMagic ||
                                get<uint32_t>(d, 0) == MhMagic64)) {
    s = sliceName(get<uint32_t>(d, 4), get<uint32_t>(d, 8));
  }

  return s.empty() ? "no Mach-O slices" : s;
}

Bytes readArchImage(const std::string &path, const std::string &arch) {
  const ArchName *an = nullptr;

  for (const auto &a : ArchNames)
    if (arch == a.name)
      an = &a;

  if (!an)
    throw Fail(EXIT_BAD_IMAGE, "unknown architecture: " + arch);

  Bytes d = readFile(path), found;
  auto match = [&](uint32_t ct, uint32_t st) {
    return ct == an->cpu && (st & 0xffffff) == an->sub;
  };

  if (isFat(d)) {
    forEachSlice(d, [&](uint32_t ct, uint32_t st, const Bytes &sl) {
      if (found.empty() && match(ct, st))
        found = sl;
    });
  } else if (d.size() >= 12 &&
             match(get<uint32_t>(d, 4), get<uint32_t>(d, 8))) {
    found = d;
  }

  if (found.empty()) {
    throw Fail(EXIT_BAD_IMAGE,
               path + ": no " + arch + " slice (has " + imageArchs(path) + ")");
  }

  return found;
}

Bytes readDylibImage(const std::string &path, uint32_t cpu, uint32_t sub,
                     int want, bool haswell) {
  Bytes d = readFile(path);

  if (!isFat(d))
    return d;

  std::unordered_map<uint32_t, Bytes> arm; // by subtype
  // the subtype of the program, another subtype
  Bytes same, other;

  // dyld grades the dylibs by the CPU of the Mac, not by the slice of the
  // program.
  const uint32_t best =
      cpu == CpuTypeX64 && haswell ? CpuSubtypeHaswell : sub & 0xffffff;

  forEachSlice(d, [&](uint32_t ct, uint32_t st, const Bytes &sl) {
    st &= 0xffffff;

    if (ct == cpu && cpu == CpuTypeArm)
      arm.emplace(st, sl);
    else if (ct == cpu && st == best && same.empty())
      same = sl;
    else if (ct == cpu && other.empty())
      other = sl;
  });

  if (cpu == CpuTypeArm) {
    // The subtypes that the processor runs, best first. armv7k has another ABI.
    std::vector<int> order = {ARM_V6};

    if (want == ARM_V7)
      order = {ARM_V7, ARM_V6};
    else if (want == ARM_V7S)
      order = {ARM_V7S, ARM_V7, ARM_V6};
    else if (want == ARM_V7K)
      order = {ARM_V7K};

    for (int s : order) {
      auto it = arm.find(s);

      if (it != arm.end() && !it->second.empty())
        return it->second;
    }
  } else if (!same.empty() || !other.empty()) {
    return same.empty() ? other : same;
  }

  throw Fail(EXIT_BAD_IMAGE, path + ": no slice for " + sliceName(cpu, sub) +
                                 " (has " + imageArchs(path) + ")");
}

Bytes readImage(const std::string &path, int want, bool arm64, bool x86,
                bool i386, bool haswell) {
  Bytes d = readFile(path);

  if (isFat(d)) {
    std::unordered_map<uint32_t, Bytes> slices; // ARM32 by subtype
    Bytes s64, s32, sx, s386;
    bool h64 = false, h64e = false, h32 = false, hx = false, sxh = false;

    forEachSlice(d, [&](uint32_t ct, uint32_t st, const Bytes &sl) {
      if (ct == CpuTypeArm) {
        slices[st & 0xffffff] = sl;
      } else if (ct == CpuTypeArm64 &&
                 (!h64 || (h64e && (st & 0xffffff) != CpuSubtypeArm64e))) {
        s64 = sl; // arm64e only if there is no arm64
        h64 = true;
        h64e = (st & 0xffffff) == CpuSubtypeArm64e;
      } else if (ct == CpuTypeArm64Ilp32 && !h32) {
        s32 = sl;
        h32 = true;
      }

      // x86_64h (subtype 8) needs a Haswell CPU, and Unicorn has no AVX: of two
      // x86_64 slices, take x86_64h only with HASWELL, else the plain one.
      else if (ct == CpuTypeX64 &&
               (!hx || (sxh != haswell &&
                        ((st & 0xffffff) == CpuSubtypeHaswell) == haswell))) {
        sx = sl;
        hx = true;
        sxh = (st & 0xffffff) == CpuSubtypeHaswell;
      } else if (ct == CpuTypeI386 && s386.empty()) {
        s386 = sl;
      }
    });

    // Without HASWELL the i386 slice replaces a lone x86_64h slice. If there is
    // neither, the x86_64h slice is returned and the run reports why it cannot
    // run.
    if (sxh && !haswell && !s386.empty())
      sx = Bytes();

    auto arm = [&]() -> Bytes * {
      for (int s : std::initializer_list<int>{want, ARM_V7, ARM_V7S, ARM_V7K}) {
        auto it = slices.find(s);

        if (it != slices.end() && !it->second.empty())
          return &it->second;
      }

      return nullptr;
    };
    Bytes none;

    if (x86) // the host's slice for --native on x86_64: x86_64, else i386
      return sx.empty() ? s386 : sx;

    if (i386)
      return s386;

    if (arm64) {
      if (!s64.empty())
        return s64;

      if (!s32.empty())
        return s32;

      if (Bytes *a = arm())
        return *a;

      return sx.empty() ? s386 : sx;
    }

    if (Bytes *a = arm())
      return *a;

    if (!s64.empty())
      return s64;

    if (!s32.empty())
      return s32;

    return sx.empty() ? s386 : sx;
  }

  return d;
}

static bool header2(const Bytes &d, uint32_t &magic, uint32_t &cpu) {
  if (d.size() < 12)
    return false;

  magic = get<uint32_t>(d, 0);
  cpu = get<uint32_t>(d, 4);
  return true;
}

bool imageIs64(const Bytes &d) {
  uint32_t m, c;
  return header2(d, m, c) && m == MhMagic64 && c == CpuTypeArm64;
}

bool imageIsArm64e(const Bytes &d) {
  return imageIs64(d) && (get<uint32_t>(d, 8) & 0xffffff) == CpuSubtypeArm64e;
}

bool imageIsX86(const Bytes &d) {
  uint32_t m, c;
  return header2(d, m, c) && m == MhMagic64 && c == CpuTypeX64;
}

bool imageIsA32(const Bytes &d) {
  uint32_t m, c;
  return header2(d, m, c) && m == MhMagic && c == CpuTypeArm64Ilp32;
}

bool imageIsI386(const Bytes &d) {
  uint32_t m, c;
  return header2(d, m, c) && m == MhMagic && c == CpuTypeI386;
}

bool isDynamic(const Bytes &d) {
  if (imageIs64(d) || imageIsX86(d))
    return get<uint32_t>(d, 24) & MhDyldlink;

  uint32_t m, c;
  if (d.size() < 28 || !header2(d, m, c) || m != MhMagic ||
      (c != CpuTypeArm && c != CpuTypeArm64Ilp32 && c != CpuTypeI386)) {
    return false;
  }

  return get<uint32_t>(d, 24) & MhDyldlink;
}

std::string defaultCpu(const std::string &path, bool native) {
  int fd = openRead(path);
  FILE *f = fd >= 0 ? fdopen(fd, "rb") : nullptr;

  if (!f) {
    if (fd >= 0)
      close(fd);

    return "a8";
  }

  uint32_t h[3];
  size_t n = fread(h, 4, 3, f);
  fclose(f);

  if (n != 3)
    return "a8";

  uint32_t magic = h[0], cpu = h[1], sub = h[2];
  if (native && magic == 0xbebafeca) { // FAT_MAGIC, big endian
#if defined(__x86_64__)
    return "haswell";
#elif defined(__i386__)
    return "penryn";
#elif defined(__arm__)
    return "a8";
#else
    return "max";
#endif
  }

  if (magic == MhMagic64 && cpu == CpuTypeArm64)
    return "max";

  if (magic == MhMagic64 && cpu == CpuTypeX64)
    return "haswell";

  if (magic == MhMagic && cpu == CpuTypeArm64Ilp32)
    return "max";

  if (magic == MhMagic && cpu == CpuTypeI386)
    return "penryn";

  if (magic != MhMagic || cpu != CpuTypeArm)
    return "a8";

  switch (sub & 0xffffff) {
  case ARM_V6:
    return "1176";
  case ARM_V7S:
    return "a15";
  case ARM_V7K:
    return "a7";
  }

  return "a8";
}

static std::string name16(const Bytes &d, uint64_t o) {
  if (o + 16 > d.size())
    throw Fail(EXIT_BAD_IMAGE, "truncated Mach-O file");

  return std::string((const char *)d.data() + o,
                     strnlen((const char *)d.data() + o, 16));
}

// The segments of an image that the loader cannot move: none for a dyld-linked
// PIE image.
static std::vector<SegInfo> fixedSegments(const Bytes &d) {
  if (get<uint32_t>(d, 12) == MhExecute &&
      (get<uint32_t>(d, 24) & (MhPie | MhDyldlink)) == (MhPie | MhDyldlink)) {
    return {};
  }

  std::vector<SegInfo> out;

  for (auto &s : machoSegments(d))
    if (s.name != "__PAGEZERO" && s.vmsize)
      out.push_back(s);

  return out;
}

uint64_t fixedLowest(const Bytes &d) {
  uint64_t lo = ~0ull;

  for (auto &s : fixedSegments(d))
    lo = std::min(lo, s.vmaddr);

  return lo;
}

uint64_t fixedHighest(const Bytes &d) {
  uint64_t hi = 0;

  for (auto &s : fixedSegments(d))
    hi = std::max(hi, s.vmaddr + s.vmsize);

  return hi;
}

// S_ATTR_PURE_INSTRUCTIONS and S_ATTR_SOME_INSTRUCTIONS.
static const uint32_t SectionInstructions = 0x80000400;

std::vector<SegInfo> machoSegments(const Bytes &d) {
  bool a32 = get<uint32_t>(d, 0) == MhMagic;

  LoadCommands commands(d, a32 ? 28 : 32);
  uint32_t cmd;
  uint64_t o;
  std::vector<SegInfo> out;

  while (commands.next(cmd, o)) {
    if (cmd == LC_SEGMENT || cmd == LC_SEGMENT_64) {
      SegInfo s;
      s.name = name16(d, o + 8);
      uint64_t first, ssize;
      uint32_t nsects;

      if (a32) {
        s.vmaddr = get<uint32_t>(d, o + 24);
        s.vmsize = get<uint32_t>(d, o + 28);
        first = o + 56;
        nsects = get<uint32_t>(d, o + 48);
        ssize = 68;
      } else {
        s.vmaddr = get<uint64_t>(d, o + 24);
        s.vmsize = get<uint64_t>(d, o + 32);
        first = o + 72;
        nsects = get<uint32_t>(d, o + 64);
        ssize = 80;
      }

      for (uint32_t k = 0; k < nsects; k++) {
        uint64_t sp = first + ssize * k;
        Section sec;
        sec.name = name16(d, sp);

        if (a32) {
          sec.addr = get<uint32_t>(d, sp + 32);
          sec.size = get<uint32_t>(d, sp + 36);
          sec.align = get<uint32_t>(d, sp + 44);
          sec.type = get<uint32_t>(d, sp + 56) & 0xff;
          sec.code = get<uint32_t>(d, sp + 56) & SectionInstructions;
        } else {
          sec.addr = get<uint64_t>(d, sp + 32);
          sec.size = get<uint64_t>(d, sp + 40);
          sec.align = get<uint32_t>(d, sp + 52);
          sec.type = get<uint32_t>(d, sp + 64) & 0xff;
          sec.code = get<uint32_t>(d, sp + 64) & SectionInstructions;
        }

        s.secs.push_back(sec);
      }

      out.push_back(s);
    }
  }

  return out;
}

void codeLoaded(Memory &mem, const Bytes &d, uint64_t slide) {
  for (auto &seg : machoSegments(d)) {
#if HAVE_DYNARMIC
    bool code = false;

    for (auto &s : seg.secs)
      code = code || s.code || s.name == "__mrunlibc";

    if (code)
      mem.imageLoaded(seg.vmaddr + slide, seg.vmsize);

#endif
    for (auto &s : seg.secs) {
      // The section of the C library (include/mrunlibc.h) has code without the
      // flag.
      if (s.code || s.name == "__mrunlibc")
        mem.codeAdded(s.addr + slide, s.size);
    }
  }
}

static SymMap symbolsOf(const Bytes &d, bool wide, bool thumb) {

  LoadCommands commands(d, wide ? 32 : 28);
  uint32_t cmd;
  uint64_t o;
  SymMap out;

  while (commands.next(cmd, o)) {
    if (cmd == LC_SYMTAB) {
      uint32_t symoff = get<uint32_t>(d, o + 8),
               nsyms = get<uint32_t>(d, o + 12),
               stroff = get<uint32_t>(d, o + 16);
      out.reserve(nsyms);
      uint64_t step = wide ? 16 : 12;

      for (uint32_t k = 0; k < nsyms; k++) {
        uint64_t s = symoff + step * k;
        uint32_t strx = get<uint32_t>(d, s);
        uint8_t typ = get<uint8_t>(d, s + 4);

        if (typ != 0x0f)
          continue; // N_SECT and N_EXT, not N_PEXT and not a debugging symbol

        uint16_t desc = get<uint16_t>(d, s + 6);
        uint64_t value =
            wide ? get<uint64_t>(d, s + 8) : get<uint32_t>(d, s + 8);

        if (!wide && thumb && (desc & 8))
          value |= 1;

        out[cstrAt(d, stroff + (uint64_t)strx)] = value;
      }

      return out;
    }
  }

  return out;
}

SymMap machoSymbols(const Bytes &d) {
  if (get<uint32_t>(d, 0) == MhMagic)
    return symbolsOf(d, false, false);

  return symbolsOf(d, true, false);
}

SymMap machoSymbols32(const Bytes &d, bool thumb) {
  return symbolsOf(d, false, thumb);
}

bool tlsRange(const Bytes &d, TlsRange &r) {
  bool haveLo = false, haveVars = false, haveInit = false;
  uint64_t lo = 0, hi = 0, init = 0, vlo = 0, vhi = 0, align = 1;

  for (auto &seg : machoSegments(d)) {
    for (auto &s : seg.secs) {
      if (s.type == S_THREAD_LOCAL_REGULAR ||
          s.type == S_THREAD_LOCAL_ZEROFILL) {
        if (!haveLo || s.addr < lo)
          lo = s.addr;

        if (!haveLo || s.addr + s.size > hi)
          hi = s.addr + s.size;

        haveLo = true;
        if (s.align < 32 && ((uint64_t)1 << s.align) > align)
          align = (uint64_t)1 << s.align;

        if (s.type == S_THREAD_LOCAL_REGULAR) {
          init += s.size;
          haveInit = true;
        }
      } else if (s.type == S_THREAD_LOCAL_VARIABLES) {
        vlo = s.addr;
        vhi = s.addr + s.size;
        haveVars = true;
      }
    }
  }

  (void)haveInit;
  if (!haveLo || !haveVars)
    return false;

  r = TlsRange{vlo, vhi, lo, init, hi - lo, align};
  return true;
}

std::string systemDir64(const Bytes &d, const std::string &arch,
                        std::string *missing) {
  static const std::unordered_map<uint32_t, const char *> Plat = {
      {1, "macos"},       {3, "tvos"},    {4, "watchos"},
      {6, "macabi"},      {7, "ios-sim"}, {8, "tvos-sim"},
      {9, "watchos-sim"}, {11, "xros"},   {12, "xros-sim"}};

  // The runtime without a platform in its name is that of iOS, for x86_64 of
  // the iOS simulator.
  const bool x86 = arch == "x86_64";
  const std::string basePlatform = x86 ? "ios-sim" : "ios";
  LoadCommands commands(d, 32);
  uint32_t cmd;
  uint64_t o;
  std::string wanted;

  while (commands.next(cmd, o)) {
    uint32_t platform = 0;

    if (cmd == LC_BUILD_VERSION) {
      platform = get<uint32_t>(d, o + 8);
    } else if (cmd == LC_VERSION_MIN_TVOS) {
      platform = x86 ? 8 : 3;
    } else if (cmd == LC_VERSION_MIN_WATCHOS) {
      platform = x86 ? 9 : 4;
    } else if (cmd == LC_VERSION_MIN_MACOSX) {
      // a minimum of macOS 10.13 or older
      return arch + "-macos";
    }

    auto it = Plat.find(platform);

    if (it != Plat.end() && it->second != basePlatform) {
      std::string dir = arch + "-" + it->second;
      struct stat st;

      if (stat((runtimeDir + "/" + dir + "/libsystem").c_str(), &st) == 0)
        return dir;

      if (wanted.empty())
        wanted = dir;
    }
  }

  if (missing)
    *missing = wanted;

  return arch;
}

bool forSimulatorOrDevice(const Bytes &d) {
  LoadCommands commands(d, get<uint32_t>(d, 0) == MhMagic64 ? 32 : 28);
  uint32_t cmd;
  uint64_t o;

  while (commands.next(cmd, o)) {
    if (cmd == LC_BUILD_VERSION) {
      const uint32_t p = get<uint32_t>(d, o + 8);
      return p != 1 && p != 6; // PLATFORM_MACOS, PLATFORM_MACCATALYST
    }

    if (cmd == LC_VERSION_MIN_IPHONEOS || cmd == LC_VERSION_MIN_TVOS ||
        cmd == LC_VERSION_MIN_WATCHOS) {
      return true;
    }
  }

  return false;
}

bool forEmbeddedDevice(const Bytes &d) {
  LoadCommands commands(d, 32);
  uint32_t cmd;
  uint64_t o;

  while (commands.next(cmd, o)) {
    if (cmd == LC_BUILD_VERSION) {
      uint32_t p = get<uint32_t>(d, o + 8);
      // PLATFORM_IOS, _TVOS, _WATCHOS, _VISIONOS
      return p == 2 || p == 3 || p == 4 || p == 11;
    }

    if (cmd == LC_VERSION_MIN_IPHONEOS || cmd == LC_VERSION_MIN_TVOS ||
        cmd == LC_VERSION_MIN_WATCHOS) {
      return true;
    }
  }

  return false;
}

bool forMacOS(const Bytes &d) {
  LoadCommands commands(d, get<uint32_t>(d, 0) == MhMagic64 ? 32 : 28);
  uint32_t cmd;
  uint64_t o;

  while (commands.next(cmd, o)) {
    if (cmd == LC_BUILD_VERSION)
      return get<uint32_t>(d, o + 8) == 1; // PLATFORM_MACOS

    if (cmd == LC_VERSION_MIN_MACOSX)
      return true;
  }

  return imageIsI386(d); // macOS is the only platform of i386
}

bool forMacOrSimulator(const Bytes &d) {
  LoadCommands commands(d, get<uint32_t>(d, 0) == MhMagic64 ? 32 : 28);
  uint32_t cmd;
  uint64_t o;

  while (commands.next(cmd, o)) {
    if (cmd == LC_BUILD_VERSION) {
      // PLATFORM_MACOS, MACCATALYST, and the simulators of iOS, tvOS, watchOS
      // and visionOS.
      const uint32_t p = get<uint32_t>(d, o + 8);
      return p == 1 || (p >= 6 && p <= 9) || p == 12;
    }

    if (cmd == LC_VERSION_MIN_MACOSX)
      return true;
  }

  return false;
}

int segmentProtection(int initprot) {
  return (initprot & 1 ? MEM_R : 0) | (initprot & 2 ? MEM_W : 0) |
         (initprot & 4 ? MEM_X : 0);
}

void checkAddress(Memory &mem, uint64_t addr, uint64_t size,
                  const std::string &path, const std::string &seg) {
  if (addr + size > mem.highestAddress()) {
    throw Fail(EXIT_BAD_IMAGE,
               fmt("%s: segment %s at 0x%llx reaches above 0x%llx, where the "
                   "native mode keeps its helper: use "
                   "--unicorn",
                   path.c_str(), seg.c_str(), (unsigned long long)addr,
                   (unsigned long long)mem.highestAddress()));
  }

  if (addr < mem.lowestAddress()) {
    throw Fail(
        EXIT_BAD_IMAGE,
        fmt("%s: segment %s at 0x%llx lies below vm.mmap_min_addr of the host "
            "(%llu): link with "
            "-pagezero_size 0x10000, lower vm.mmap_min_addr or use --unicorn",
            path.c_str(), seg.c_str(), (unsigned long long)addr,
            (unsigned long long)mem.lowestAddress()));
  }
}

// Go runs on small stacks without a guard page and takes signals on another
// stack, so the stubs, which save registers below the red zone, could write
// into a neighbouring stack.
uint64_t stubSizeOf(const Memory &mem, const Bytes &d) {
  uint64_t size = 0;

  for (auto &seg : machoSegments(d)) {
    size = seg.name == "__TEXT" ? seg.vmsize : size;

    for (auto &s : seg.secs)
      if (s.name == "__go_buildinfo")
        return 0;
  }

  return size ? mem.stubSize(size) : 0;
}

uint64_t findStubs(Memory &mem, uint64_t lo, uint64_t hi, uint64_t size) {
  // What the loader maps later: the heap, the stack and the dylibs of a 32-bit
  // program lie from HeapBase to 2 GB, the dylibs of a 64-bit program from 12
  // GB up.
  auto usable = [&](uint64_t a) {
    if (a < mem.lowestAddress() ||
        (a + size > HeapBase && (a < 1ull << 31 || a + size > 3ull << 32))) {
      return false;
    }

    for (uint64_t p = a; p < a + size; p += PageSize) {
      uint8_t b;

      if (mem.read(p, &b, 1)) // the C library, or another segment
        return false;
    }

    return true;
  };
  const uint64_t unit = 0x10000, before = lo & ~(unit - 1),
                 behind = roundup(hi, unit);

  if (before > size && usable(before - size))
    return before - size;

  return size && usable(behind) ? behind : 0;
}

void patchImage(Memory &mem, const Bytes &d, uint64_t slide, uint64_t stubs,
                uint64_t stubSize) {
  for (auto &seg : machoSegments(d))
    if (stubs && seg.name == "__TEXT")
      mem.patchText(seg.vmaddr + slide, seg.vmsize, stubs, stubSize);
}

uint64_t loadMacho(Memory &mem, const Bytes &d, const std::string &path,
                   int bits) {
  if (d.size() < 28)
    throw Fail(EXIT_BAD_IMAGE, path + ": too short for a Mach-O file");

  uint32_t magic = get<uint32_t>(d, 0), cpu = get<uint32_t>(d, 4),
           ftype = get<uint32_t>(d, 12), flags = get<uint32_t>(d, 24);
  if (bits == 64) {
    if (magic != MhMagic64 || (cpu != CpuTypeArm64 && cpu != CpuTypeX64))
      throw Fail(EXIT_BAD_IMAGE, path + ": not an arm64 or x86_64 Mach-O file");

  } else if (magic != MhMagic ||
             (cpu != CpuTypeArm && cpu != CpuTypeArm64Ilp32 &&
              cpu != CpuTypeI386)) {
    throw Fail(EXIT_BAD_IMAGE,
               path + ": not a 32-bit ARM, arm64_32 or i386 Mach-O file");
  }

  bool a32 = bits == 32 && cpu == CpuTypeArm64Ilp32;
  if (ftype != MhExecute) {
    throw Fail(EXIT_BAD_IMAGE,
               fmt("%s: not an executable (filetype %d)", path.c_str(), ftype));
  }

  if (flags & MhPie) {
    throw Fail(EXIT_BAD_IMAGE,
               path + ": PIE images are not supported (link with -no_pie)");
  }

  if (flags & MhDyldlink) {
    throw Fail(EXIT_BAD_IMAGE,
               path + ": dyld-linked image (link with -static)");
  }

  LoadCommands commands(d, bits == 32 ? 28 : 32);
  uint32_t cmd;
  uint64_t o;
  bool haveEntry = false;
  uint64_t entry = 0;

  struct Seg {
    std::string name;
    uint64_t vmaddr, vmsize, fileoff, filesize;
    int initprot;
  };

  std::vector<Seg> segs;

  while (commands.next(cmd, o)) {
    if (cmd == (bits == 32 ? LC_SEGMENT : LC_SEGMENT_64)) {
      Seg s;
      s.name = name16(d, o + 8);

      if (bits == 32) {
        s.vmaddr = get<uint32_t>(d, o + 24);
        s.vmsize = get<uint32_t>(d, o + 28);
        s.fileoff = get<uint32_t>(d, o + 32);
        s.filesize = get<uint32_t>(d, o + 36);
        s.initprot = get<uint32_t>(d, o + 44);
      } else {
        s.vmaddr = get<uint64_t>(d, o + 24);
        s.vmsize = get<uint64_t>(d, o + 32);
        s.fileoff = get<uint64_t>(d, o + 40);
        s.filesize = get<uint64_t>(d, o + 48);
        s.initprot = get<int32_t>(d, o + 60);
      }

      segs.push_back(s);
    } else if (cmd == LC_UNIXTHREAD && bits == 64 && cpu == CpuTypeX64) {
      uint32_t flavor = get<uint32_t>(d, o + 8),
               count = get<uint32_t>(d, o + 12);

      if (flavor != X86ThreadState64 || count < 42) {
        throw Fail(EXIT_BAD_IMAGE, fmt("%s: unexpected thread state flavor %d",
                                       path.c_str(), flavor));
      }

      entry = get<uint64_t>(d, o + 16 + 8 * 16);
      haveEntry = true;
    } else if (cmd == LC_UNIXTHREAD && (bits == 64 || a32)) {
      uint32_t flavor = get<uint32_t>(d, o + 8),
               count = get<uint32_t>(d, o + 12);

      if (flavor != ArmThreadState64 || count < 68) {
        throw Fail(EXIT_BAD_IMAGE, fmt("%s: unexpected thread state flavor %d",
                                       path.c_str(), flavor));
      }

      entry = get<uint64_t>(d, o + 16 + 8 * 32);
      haveEntry = true;
    } else if (cmd == LC_UNIXTHREAD && cpu == CpuTypeI386) {
      uint32_t flavor = get<uint32_t>(d, o + 8),
               count = get<uint32_t>(d, o + 12);

      if (flavor != X86ThreadState32 || count < 16) {
        throw Fail(EXIT_BAD_IMAGE, fmt("%s: unexpected thread state flavor %d",
                                       path.c_str(), flavor));
      }

      entry = get<uint32_t>(d, o + 16 + 4 * 10); // eip of i386_thread_state_t
      haveEntry = true;
    } else if (cmd == LC_UNIXTHREAD) {
      uint32_t flavor = get<uint32_t>(d, o + 8),
               count = get<uint32_t>(d, o + 12);

      if (flavor != 1 || count < 17) {
        throw Fail(EXIT_BAD_IMAGE, fmt("%s: unexpected thread state flavor %d",
                                       path.c_str(), flavor));
      }

      entry = get<uint32_t>(d, o + 16 + 4 * 15);
      if (get<uint32_t>(d, o + 16 + 4 * 16) & 0x20)
        entry |= 1;

      haveEntry = true;
    } else if (!isHarmlessCmd(cmd)) {
      throw unsupportedCmd(path, cmd);
    }
  }

  if (!haveEntry)
    throw Fail(EXIT_BAD_IMAGE, path + ": no LC_UNIXTHREAD");

  for (auto &s : segs) {
    if (s.vmsize == 0 || s.name == "__PAGEZERO")
      continue;

    if (s.vmaddr & (PageSize - 1)) {
      throw Fail(EXIT_BAD_IMAGE,
                 path + ": segment " + s.name + " is not page aligned");
    }

    if (s.fileoff + s.filesize > d.size()) {
      throw Fail(EXIT_BAD_IMAGE,
                 path + ": segment " + s.name + " exceeds the file");
    }

    if (s.vmaddr + s.vmsize >= StackTop - stackSize &&
        s.vmaddr < StackTop + PageSize) {
      throw Fail(EXIT_BAD_IMAGE,
                 path + ": segment " + s.name + " overlaps the stack");
    }

    if (inHeap(s.vmaddr) || inHeap(s.vmaddr + s.vmsize - 1)) {
      throw Fail(EXIT_BAD_IMAGE,
                 path + ": segment " + s.name + " overlaps the heap area");
    }

    uint64_t size = roundup(s.vmsize);
    checkAddress(mem, s.vmaddr, size, path, s.name);

    // Write while the pages are writable, then apply the segment's protection.
    mem.mmapOrDie(s.vmaddr, size, MEM_ALL);
    mem.mustWrite(s.vmaddr, d.data() + s.fileoff, s.filesize);

    if (!mem.protect(s.vmaddr, size, segmentProtection(s.initprot)))
      throw Fail(EXIT_INTERNAL, "internal error: mem_protect");
  }

  codeLoaded(mem, d, 0);
  return entry;
}

static bool isThreadStarts(const SegInfo &seg, const Section &s) {
  return seg.name == "__TEXT" && s.name == "__thread_starts";
}

bool hasStaticPointers(const Bytes &d) {
  for (auto &seg : machoSegments(d)) {
    for (auto &s : seg.secs)
      if (isThreadStarts(seg, s))
        return true;
  }

  return false;
}

void fixStaticPointers(Memory &mem, const Bytes &d, const std::string &path) {
  if (!imageIsArm64e(d))
    return;

  uint64_t machHeader = 0, next = 0; // NEXT: behind the last slot
  const auto segments = machoSegments(d);
  auto bad = [&](const char *what, uint64_t v) {
    return Fail(EXIT_BAD_IMAGE, fmt("%s: __thread_starts: %s 0x%llx",
                                    path.c_str(), what, (unsigned long long)v));
  };
  auto inSegment = [&](uint64_t addr) {
    for (auto &seg : segments) {
      if (seg.name != "__PAGEZERO" && seg.vmsize >= 8 && addr >= seg.vmaddr &&
          addr - seg.vmaddr <= seg.vmsize - 8) {
        return true;
      }
    }

    return false;
  };

  for (auto &seg : segments)
    if (seg.name == "__TEXT")
      machHeader = seg.vmaddr;

  std::vector<AuthPointer> pointers;

  for (auto &seg : segments) {
    for (auto &s : seg.secs) {
      if (!isThreadStarts(seg, s))
        continue;

      if (s.size < 4 || s.size % 4 || s.addr < seg.vmaddr ||
          s.addr - seg.vmaddr > seg.vmsize ||
          s.size > seg.vmsize - (s.addr - seg.vmaddr)) {
        throw bad("section of size", s.size);
      }

      // A word of flags (1: the stride is 8 bytes, else 4), then the offsets of
      // the first slots from the mach header, in ascending order.
      const uint64_t flags = mem.readWord(s.addr, 4),
                     stride = flags & 1 ? 8 : 4;

      if (flags > 1)
        throw bad("unknown flags", flags);

      for (uint64_t o = 4; o + 4 <= s.size; o += 4) {
        const uint64_t start = mem.readWord(s.addr + o, 4);

        if (start == 0xffffffff)
          break;

        for (uint64_t addr = machHeader + start;;) {
          if (addr < next || !inSegment(addr)) {
            throw bad(addr < next ? "overlapping chains at"
                                  : "a chain leaves the segments at",
                      addr);
          }

          next = addr + 8;
          const Arm64eSlot slot(mem.readWord(addr, 8));

          if (slot.bind())
            throw bad("a bind at", addr);

          const uint64_t value = slot.target(machHeader, 0, false);

          if (slot.auth())
            pointers.push_back(slot.pointer(addr, value));
          else
            mem.writeWord(addr, value, 8);

          if (!slot.next())
            break;

          addr += slot.next() * stride;
        }
      }
    }
  }

  mem.writeAuthPointers(pointers);
  signFunctionTables(mem, d, 0);
}

void signFunctionTables(Memory &mem, const Bytes &d, uint64_t slide) {
  std::vector<AuthPointer> functions;

  if (!mem.checksPointers())
    return;

  for (auto &seg : machoSegments(d)) {
    for (auto &s : seg.secs) {
      const uint64_t step = s.type == S_THREAD_LOCAL_VARIABLES ? 24
                            : s.type == S_MOD_INIT_FUNC_POINTERS ||
                                    s.type == S_MOD_TERM_FUNC_POINTERS
                                ? 8
                                : 0;

      for (uint64_t o = 0; step && o + step <= s.size; o += step) {
        const uint64_t addr = s.addr + slide + o,
                       function = mem.stripPointer(mem.readWord(addr, 8));

        if (function)
          functions.push_back({addr, function, 0, false, 0});
      }
    }
  }

  mem.writeAuthPointers(functions);
}

uint64_t loadImage(Memory &mem, const Bytes &d, const std::string &path) {
  if (imageIs64(d) || imageIsX86(d))
    return loadMacho(mem, d, path, 64);

  return loadMacho(mem, d, path, 32);
}
