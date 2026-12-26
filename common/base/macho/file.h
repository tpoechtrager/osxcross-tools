/***********************************************************************
 *  OSXCross tools                                                     *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see common/COPYING.                         *
 ***********************************************************************/

#ifndef OSXCROSS_COMMON_BASE_MACHO_FILE_H
#define OSXCROSS_COMMON_BASE_MACHO_FILE_H

// The architectures of a thin or universal ("fat") Mach-O file.

#include <cstdint>
#include <string>
#include <vector>

#include "common/base/util/bytes.h"

namespace macho {

// One architecture of a universal file; for a thin file, the whole file.
struct Slice {
  Slice() : cpuType(0), cpuSubtype(0), offset(0), size(0), align(0) {}

  uint32_t cpuType;
  uint32_t cpuSubtype;
  uint64_t offset;
  uint64_t size;
  uint32_t align; // log2 of the alignment of the slice in a universal file
};

struct Container {
  Container() : fat(false), fat64(false), headerSize(0) {}

  bool fat;   // a universal file
  bool fat64; // with 64-bit offsets and sizes (fat_arch_64)
  uint64_t headerSize; // of the universal header with its list of slices
  std::vector<Slice> slices;
};

// True if the data starts with the magic of a thin or universal Mach-O
// file. Java class files share the magic of universal files and are told
// apart by the number of architectures.
bool isMachO(const util::Bytes &data);

// The bytes that hold any header that parseContainer() accepts.
const size_t MaxContainerHeaderSize = 8 + 30 * 32;

// The same for a file of 'fileSize' bytes of which only the first 'size' are
// in 'data' (the whole file if it is shorter than MaxContainerHeaderSize).
bool parseContainerHeader(const uint8_t *data, size_t size, uint64_t fileSize,
                          Container &container, std::string &error);

// Reads the header of a thin or universal file. Fails for anything else,
// and for slices that are outside of the file or overlap. The error message
// does not name the file.
bool parseContainer(const util::Bytes &data, Container &container,
                    std::string &error);

// The indexes of the slices in the order in which Apple's codesign lists
// the architectures: by CPU type and subtype, compared as signed numbers.
// With 'nativeFirst', the slice that a Mac with the CPU of this host would
// run comes first: x86_64, else i386, on x86 hosts; arm64e, else arm64,
// on ARM hosts; else the first slice of the file. Apple's codesign shows
// that one with -d and checks it first.
std::vector<size_t> getSliceOrder(const Container &container,
                                  bool nativeFirst);

// Writes a universal file with the slices in the order of
// container.slices, which supplies the CPU types. As Apple's codesign does
// when it signs or removes a signature, every slice starts at a multiple
// of 16 KiB (alignment 2^14), the first one at 16 KiB, whatever the
// alignments before. For a thin container, the result is the single slice.
util::Bytes assemble(const Container &container,
                     const std::vector<util::Bytes> &slices);

// The largest end of a slice in a universal file with 32-bit entries.
constexpr uint64_t Fat32Limit = 0xffffffffu;

// False if assemble() cannot write slices of these sizes, in the order of
// container.slices: a universal file with 32-bit entries ends below 4 GiB.
// Tests lower 'limit' to reach this with small files.
bool checkSliceSizes(const Container &container,
                     const std::vector<uint64_t> &sizes, std::string &error,
                     uint64_t limit = Fat32Limit);

// The same, but a thin file moves its slice instead of copying it.
util::Bytes assemble(const Container &container,
                     std::vector<util::Bytes> &&slices);

} // namespace macho

#endif // OSXCROSS_COMMON_BASE_MACHO_FILE_H
