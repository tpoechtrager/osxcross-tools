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

// Reading a file, the slices of a fat file and the type of a thin one. See
// macho/file.h.
#include <fcntl.h>
#include "macho/file.h"
#include "macho/format.h"
#include "support/own-descriptors.h"
#include <cstdio>
#include <set>
#include <sys/stat.h>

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
