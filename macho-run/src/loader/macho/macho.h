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

#ifndef OSXCROSS_MACHO_RUN_MACHO_MACHO_H
#define OSXCROSS_MACHO_RUN_MACHO_MACHO_H

// Reading Mach-O files: fat files, segments, sections, symbols, the static
// loader.

#include "cpu/memory.h"

const uint32_t MhMagic = 0xfeedface, MhMagic64 = 0xfeedfacf;
const uint32_t MhExecute = 2, MhDylib = 6, MhBundle = 8, MhPie = 0x200000,
               MhDyldlink = 0x4;
const uint32_t CpuTypeArm = 12, CpuTypeArm64 = 0x0100000c,
               CpuTypeArm64Ilp32 = 0x0200000c, CpuTypeX64 = 0x01000007,
               CpuTypeI386 = 7;
const uint32_t X86ThreadState32 = 1, X86ThreadState64 = 4, ArmThreadState64 = 6,
               CpuSubtypeArm64e = 2, CpuSubtypeHaswell = 8;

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

enum SectionType {
  S_MOD_INIT_FUNC_POINTERS = 0x9,
  S_MOD_TERM_FUNC_POINTERS = 0xa,
  S_THREAD_LOCAL_REGULAR = 0x11,
  S_THREAD_LOCAL_ZEROFILL = 0x12,
  S_THREAD_LOCAL_VARIABLES = 0x13
};

Fail unsupportedCmd(const std::string &path, uint32_t cmd);
// load commands of a static image that need no work
bool isHarmlessCmd(uint32_t cmd);
bool isDylibHarmlessCmd(uint32_t cmd); // the same for a dylib

struct Section {
  std::string name;
  uint64_t addr, size;
  int type;
  int align; // log2
  bool code; // has instructions
};

struct SegInfo {
  std::string name;
  uint64_t vmaddr, vmsize;
  std::vector<Section> secs;
};

struct TlsRange {
  uint64_t varsLo, varsHi, lo, init, total, align;
};

// The bytes of the image of PATH. A fat file gives its x86_64 slice if X86 is
// set, its i386 slice if I386 is set, its arm64 slice (else its arm64e slice)
// if ARM64 is set, else its 32-bit slice (WANT is the preferred ARM subtype);
// the i386 slice comes last in every other choice. An x86_64h slice is taken
// with HASWELL, else only if the file has neither x86_64 nor i386. Empty if the
// file has no suitable slice.
Bytes readImage(const std::string &path, int want, bool arm64, bool x86 = false,
                bool i386 = false, bool haswell = false);
// The slice NAME (armv7, arm64, x86_64h, ...) of PATH; fails if the file has
// none.
Bytes readArchImage(const std::string &path, const std::string &name);
// nullptr if NAME is no architecture
const char *archCpuModel(const std::string &name);
// "armv7, arm64", for messages
std::string imageArchs(const std::string &path);
// the architecture of a thin file
std::string sliceArch(const Bytes &image);
// The slice of the dylib PATH for a program of CPU type CPU and subtype SUB, as
// dyld picks it: the CPU type of the program, and for 32-bit ARM the best
// subtype that the processor (subtype WANT) runs. An x86_64 program gets the
// x86_64h slice if HASWELL is set, like dyld on a Haswell Mac. A thin file is
// returned as it is; fails if a fat file has no such slice.
Bytes readDylibImage(const std::string &path, uint32_t cpu, uint32_t sub,
                     int want, bool haswell = false);
bool imageIs64(const Bytes &d);     // thin arm64 or arm64e
bool imageIsArm64e(const Bytes &d); // thin arm64e
bool imageIsX86(const Bytes &d);    // thin x86_64
bool imageIsA32(const Bytes &d);    // thin arm64_32
bool imageIsI386(const Bytes &d);   // thin i386
bool isDynamic(const Bytes &d);

// The processor name for the program PATH (the CPU subtype of a thin file):
// "max" for arm64, else a7, a8... With NATIVE, a universal binary gets the
// processor of the host, so that its slice runs.
std::string defaultCpu(const std::string &path, bool native = false);

std::vector<SegInfo> machoSegments(const Bytes &d);

// Tells MEM where the code of the image D is, which is mapped and has its final
// contents (Memory::codeAdded).
void codeLoaded(Memory &mem, const Bytes &d, uint64_t slide);
// The lowest address that the image needs at its linked address: its lowest
// segment (without __PAGEZERO), or ~0 for a dyld-linked PIE image, which the
// loader can move.
uint64_t fixedLowest(const Bytes &d);
// The end of the highest of those segments, or 0.
uint64_t fixedHighest(const Bytes &d);
// external defined symbols, 64 bit or arm64_32
SymMap machoSymbols(const Bytes &d);
// 32-bit image (bit 0 set for Thumb)
SymMap machoSymbols32(const Bytes &d, bool thumb = true);
bool tlsRange(const Bytes &d, TlsRange &out);

// directory in build/macho-runtime/ of the C library image for the platform of
// the 64-bit program D (its LC_BUILD_VERSION or LC_VERSION_MIN_*). If that
// directory is not built, it returns ARCH, the runtime of iOS or of the iOS
// simulator, and sets *MISSING to the one that the program needs.
std::string systemDir64(const Bytes &d, const std::string &arch,
                        std::string *missing = nullptr);
// D is built for a platform other than macOS and Mac Catalyst. False without a
// platform load command.
bool forSimulatorOrDevice(const Bytes &d);
// D is built for a device other than a Mac: iOS, tvOS, watchOS or visionOS, not
// a simulator or Mac Catalyst (LC_BUILD_VERSION or LC_VERSION_MIN_*).
bool forEmbeddedDevice(const Bytes &d);
// D is built for macOS (not Mac Catalyst or a simulator).
bool forMacOS(const Bytes &d);
// D is built for macOS, Mac Catalyst or a simulator (LC_BUILD_VERSION or
// LC_VERSION_MIN_MACOSX).
bool forMacOrSimulator(const Bytes &d);

// Reads of PATH use the descriptor FD instead of opening the file. Needed for a
// program that the kernel opened for us (binfmt_misc flag O) and that the user
// may execute but not read.
void useOpenedProgram(const std::string &path, int fd);

extern std::string machoRunDir; // the macho-run directory
extern std::string runtimeDir;  // its build/macho-runtime/

// Map a static image and return its entry point. BITS is 32 or 64.
uint64_t loadMacho(Memory &mem, const Bytes &d, const std::string &path,
                   int bits);
// Fails when segment SEG of SIZE bytes at ADDR lies outside what the runner can
// map (Memory::lowestAddress, Memory::highestAddress).
void checkAddress(Memory &mem, uint64_t addr, uint64_t size,
                  const std::string &path, const std::string &seg);
// The size of the area for stubs that the runner wants for the text of the
// image D (Memory::stubSize), 0: none.
uint64_t stubSizeOf(const Memory &mem, const Bytes &d);
// The address of a free area of SIZE bytes near the program, whose segments are
// from LO to HI, 0: none.
uint64_t findStubs(Memory &mem, uint64_t lo, uint64_t hi, uint64_t size);
// Memory::patchText for the image D of a dyld-linked program, slid by SLIDE.
// The segments must have their final protection.
void patchImage(Memory &mem, const Bytes &d, uint64_t slide, uint64_t stubs,
                uint64_t stubSize);
uint64_t loadImage(Memory &mem, const Bytes &d, const std::string &path);
// The pointers of the static arm64e image D, which loadMacho has mapped: ld64
// links them into chains with -threaded_starts_section. Nothing to do for other
// images.
//
// hasStaticPointers: the section with the starts of the chains exists.
bool hasStaticPointers(const Bytes &d);
void fixStaticPointers(Memory &mem, const Bytes &d, const std::string &path);

// Sign as function pointers what the linker leaves unsigned in the arm64e image
// D and dyld signs: the first word of the thread-local descriptors, and the
// initializers and terminators, some of which have other signatures in the
// file. Their slots are bound already.
void signFunctionTables(Memory &mem, const Bytes &d, uint64_t slide);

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

int segmentProtection(int initprot);

#endif // OSXCROSS_MACHO_RUN_MACHO_MACHO_H
