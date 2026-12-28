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

#ifndef OSXCROSS_COMMON_BASE_MACHO_IMAGE_H
#define OSXCROSS_COMMON_BASE_MACHO_IMAGE_H

// The parts of a thin Mach-O file that code signing reads: the header, the
// segments, LC_CODE_SIGNATURE, LC_UUID, the platform and the embedded
// Info.plist. Both byte orders: x86 and ARM files are little-endian,
// PowerPC files big-endian. The fields are decoded to host order.

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "common/base/util/bytes.h"

namespace macho {

struct Section {
  std::string name;
  uint64_t address;
  uint64_t size;
  uint32_t offset; // in the file; 0 for zero-fill sections
  uint32_t flags;
};

struct Segment {
  std::string name;
  uint64_t vmAddress;
  uint64_t vmSize;
  uint64_t fileOffset;
  uint64_t fileSize;
  size_t commandOffset; // of its load command in the slice
  std::vector<Section> sections;
};

// A platform with its minimum and SDK version from LC_BUILD_VERSION or an
// LC_VERSION_MIN_* command. Mac Catalyst binaries that also run on macOS
// ("zippered") have two.
struct BuildVersion {
  uint32_t platform;
  uint32_t minOS; // packed xxxx.yy.zz
  uint32_t sdk;
};

struct Image {
  Image();

  bool is64;
  bool bigEndian; // the byte order of the fields in the file
  uint32_t cpuType;
  uint32_t cpuSubtype;
  uint32_t fileType;
  uint32_t flags;
  size_t headerSize;    // 28 or 32
  uint32_t commandCount;
  uint32_t commandsSize;
  std::vector<Segment> segments;

  // The first byte after the load commands that belongs to a section or a
  // segment. The load commands may grow up to it.
  uint64_t firstContentOffset;

  bool hasSignature;
  size_t signatureCommandOffset;
  uint32_t signatureOffset;
  uint32_t signatureSize;

  // The end of the string table of LC_SYMTAB; 0 if there is none.
  uint64_t stringTableEnd;

  bool hasUUID;
  uint8_t uuid[16];

  // The LC_BUILD_VERSION commands first, then the LC_VERSION_MIN_* ones,
  // each in file order: Apple's codesign reads the first LC_BUILD_VERSION
  // even after an LC_VERSION_MIN_MACOSX (MachOBase::version() in
  // libsecurity_utilities), and so does front().
  std::vector<BuildVersion> buildVersions;

  // __TEXT,__info_plist; size 0 if there is none.
  uint64_t infoPlistOffset;
  uint64_t infoPlistSize;

  // nullptr if there is none.
  const Segment *findSegment(const std::string &name) const;

  // The platform of the first build version, 0 if there is none.
  uint32_t getPlatform() const;
};

// The platforms that the image is for, in the order of its build versions
// and each one once. An old iOS, tvOS or watchOS object for an Intel CPU is
// for a simulator. Empty if it names none.
std::vector<uint32_t> getTargetPlatforms(const Image &image);

// Reads the header and the load commands. Fails for data that is not a
// thin Mach-O file or whose load commands or segments do not fit into it.
bool parseImage(const util::Bytes &slice, Image &image, std::string &error);
bool parseImage(const uint8_t *slice, size_t sliceSize, Image &image,
                std::string &error);

} // namespace macho

#endif // OSXCROSS_COMMON_BASE_MACHO_IMAGE_H
