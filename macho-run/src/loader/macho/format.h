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

#ifndef OSXCROSS_MACHO_RUN_MACHO_FORMAT_H
#define OSXCROSS_MACHO_RUN_MACHO_FORMAT_H

// The Mach-O format: constants, load commands, segments and symbols.

#include "cpu/memory.h"

// MH_MAGIC and MH_MAGIC_64 of <mach-o/loader.h>
const uint32_t MhMagic = 0xfeedface, MhMagic64 = 0xfeedfacf;
// MH_EXECUTE, MH_DYLIB and MH_BUNDLE (file types), MH_PIE and MH_DYLDLINK
// (flags) of <mach-o/loader.h>
const uint32_t MhExecute = 2, MhDylib = 6, MhBundle = 8, MhPie = 0x200000,
               MhDyldlink = 0x4;
// CPU_TYPE_* of <mach/machine.h>; Ilp32 is CPU_TYPE_ARM64_32
const uint32_t CpuTypeArm = 12, CpuTypeArm64 = 0x0100000c,
               CpuTypeArm64Ilp32 = 0x0200000c, CpuTypeX64 = 0x01000007,
               CpuTypeI386 = 7;
// x86_THREAD_STATE32, x86_THREAD_STATE64 and ARM_THREAD_STATE64 (flavors of
// <mach/*/thread_status.h>), CPU_SUBTYPE_ARM64E and CPU_SUBTYPE_X86_64_H
const uint32_t X86ThreadState32 = 1, X86ThreadState64 = 4, ArmThreadState64 = 6,
               CpuSubtypeArm64e = 2, CpuSubtypeHaswell = 8;

// Named as in <mach-o/loader.h>.
enum LoadCommand : uint32_t {
  LC_SEGMENT = 0x1,
  LC_SYMTAB = 0x2,
  LC_THREAD = 0x4,
  LC_UNIXTHREAD = 0x5,
  LC_DYSYMTAB = 0xb,
  LC_LOAD_DYLIB = 0xc,
  LC_ID_DYLIB = 0xd,
  LC_LOAD_DYLINKER = 0xe,
  LC_SEGMENT_64 = 0x19,
  LC_UUID = 0x1b,
  LC_CODE_SIGNATURE = 0x1d,
  LC_SEGMENT_SPLIT_INFO = 0x1e,
  LC_ENCRYPTION_INFO = 0x21,
  LC_DYLD_INFO = 0x22,
  LC_VERSION_MIN_MACOSX = 0x24,
  LC_VERSION_MIN_IPHONEOS = 0x25,
  LC_FUNCTION_STARTS = 0x26,
  LC_DYLD_ENVIRONMENT = 0x27,
  LC_DATA_IN_CODE = 0x29,
  LC_SOURCE_VERSION = 0x2a,
  LC_DYLIB_CODE_SIGN_DRS = 0x2b,
  LC_ENCRYPTION_INFO_64 = 0x2c,
  LC_LINKER_OPTION = 0x2d,
  LC_LINKER_OPTIMIZATION_HINT = 0x2e,
  LC_VERSION_MIN_TVOS = 0x2f,
  LC_VERSION_MIN_WATCHOS = 0x30,
  LC_NOTE = 0x31,
  LC_SUB_FRAMEWORK = 0x12,
  LC_SUB_UMBRELLA = 0x13,
  LC_SUB_CLIENT = 0x14,
  LC_SUB_LIBRARY = 0x15,
  LC_BUILD_VERSION = 0x32,
  LC_LOAD_WEAK_DYLIB = 0x80000018,
  LC_RPATH = 0x8000001c,
  LC_REEXPORT_DYLIB = 0x8000001f,
  LC_DYLD_INFO_ONLY = 0x80000022,
  LC_LOAD_UPWARD_DYLIB = 0x80000023,
  LC_MAIN = 0x80000028,
  LC_DYLD_EXPORTS_TRIE = 0x80000033,
  LC_DYLD_CHAINED_FIXUPS = 0x80000034,
};

// Section types, named as in <mach-o/loader.h>.
enum SectionType {
  S_MOD_INIT_FUNC_POINTERS = 0x9,
  S_MOD_TERM_FUNC_POINTERS = 0xa,
  S_THREAD_LOCAL_REGULAR = 0x11,
  S_THREAD_LOCAL_ZEROFILL = 0x12,
  S_THREAD_LOCAL_VARIABLES = 0x13
};

// The error for a load command that the loader does not handle.
Fail unsupportedCmd(const std::string &path, uint32_t cmd);
// load commands of a static image that need no work
bool isHarmlessCmd(uint32_t cmd);
bool isDylibHarmlessCmd(uint32_t cmd); // the same for a dylib

// A section of a segment, as linked.
struct Section {
  std::string name;
  uint64_t addr, size;
  int type;
  int align; // log2
  bool code; // has instructions
};

// A segment and its sections, as linked.
struct SegInfo {
  std::string name;
  uint64_t vmaddr, vmsize;
  std::vector<Section> secs;
};

// The thread-local variables of an image: the descriptors (__thread_vars), the
// initial contents from LO on (INIT bytes of it from the file), their size and
// alignment.
struct TlsRange {
  uint64_t varsLo, varsHi, lo, init, total, align;
};

// The segments of the thin file D, in the order of its load commands.
std::vector<SegInfo> machoSegments(const Bytes &d);

// external defined symbols, 64 bit or arm64_32
SymMap machoSymbols(const Bytes &d);
// 32-bit image (bit 0 set for Thumb)
SymMap machoSymbols32(const Bytes &d, bool thumb = true);
// False when D has no thread-local variables.
bool tlsRange(const Bytes &d, TlsRange &out);

// The name of a segment or section at offset O: 16 bytes, padded with NULs.
std::string name16(const Bytes &d, uint64_t o);

// A pointer slot in the chains of arm64e images (dyld_chained_ptr_arm64e_* of
// <mach-o/fixup-chains.h>, and the threads of BIND_OPCODE_THREADED, which have
// the same layout).
class Arm64eSlot {
  uint64_t raw;

public:
  explicit Arm64eSlot(uint64_t raw) : raw(raw) {}

  bool auth() const { return raw >> 63; }

  bool bind() const { return raw >> 62 & 1; }

  // Distance to the next slot, in units of the stride of the format.
  uint64_t next() const { return raw >> 51 & 0x7ff; }

  uint64_t ordinal(int bits) const { return raw & ((1ull << bits) - 1); }

  // Of a bind without a signature: 19 bits, signed.
  int64_t addend() const { return (int64_t)(raw << 13) >> 45; }

  // Of a rebase. MACHHEADER: the address of the image. The target of a signed
  // pointer is always an offset from it, that of another one with OFFSETS, else
  // an address that moves with SLIDE.
  uint64_t target(uint64_t machHeader, uint64_t slide, bool offsets) const {
    if (auth())
      return machHeader + (raw & 0xffffffff);

    return ((raw & 0x7ffffffffffull) + (offsets ? machHeader : slide)) |
           (raw >> 43 & 0xff) << 56;
  }

  AuthPointer pointer(uint64_t addr, uint64_t value) const {
    return {addr, value, (uint16_t)(raw >> 32), (raw >> 48 & 1) != 0,
            (uint8_t)(raw >> 49 & 3)};
  }
};

// Advance once per command, even when the caller ignores its payload.
class LoadCommands {
  const Bytes &data;
  uint64_t nextOffset;
  uint32_t remaining;

public:
  LoadCommands(const Bytes &data, uint64_t headerSize)
      : data(data), nextOffset(headerSize), remaining(get<uint32_t>(data, 16)) {
  }

  bool next(uint32_t &type, uint64_t &offset) {
    if (!remaining)
      return false;

    offset = nextOffset;
    type = get<uint32_t>(data, offset);
    nextOffset += get<uint32_t>(data, offset + 4);
    --remaining;
    return true;
  }
};

#endif // OSXCROSS_MACHO_RUN_MACHO_FORMAT_H
