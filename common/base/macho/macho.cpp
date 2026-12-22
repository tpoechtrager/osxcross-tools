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

#include "common/base/macho/macho.h"

#include "common/base/util/bytes.h"

namespace macho {

namespace {

struct ArchInfo {
  const char *name;
  uint32_t cpuType;
  uint32_t cpuSubtype;
};

const ArchInfo Archs[] = {
    {"x86_64", CPUTypeX8664, CPUSubtypeX86All},
    {"x86_64h", CPUTypeX8664, CPUSubtypeX8664H},
    {"i386", CPUTypeX86, CPUSubtypeX86All},
    {"arm64", CPUTypeARM64, CPUSubtypeARM64All},
    {"arm64e", CPUTypeARM64, CPUSubtypeARM64E},
    {"arm64_32", CPUTypeARM6432, CPUSubtypeARM6432V8},
    {"armv7", CPUTypeARM, CPUSubtypeARMV7},
    {"armv7s", CPUTypeARM, CPUSubtypeARMV7S},
    {"armv7k", CPUTypeARM, CPUSubtypeARMV7K},
    {"armv6", CPUTypeARM, CPUSubtypeARMV6},
    {"ppc", CPUTypePPC, CPUSubtypePPCAll},
    {"ppc750", CPUTypePPC, CPUSubtypePPC750},
    {"ppc7400", CPUTypePPC, CPUSubtypePPC7400},
    {"ppc7450", CPUTypePPC, CPUSubtypePPC7450},
    {"ppc970", CPUTypePPC, CPUSubtypePPC970},
    {"ppc64", CPUTypePPC64, CPUSubtypePPCAll},
    {"ppc970-64", CPUTypePPC64, CPUSubtypePPC970},
};

} // unnamed namespace

std::string getArchName(uint32_t cpuType, uint32_t cpuSubtype) {
  const uint32_t subtype = cpuSubtype & CPUSubtypeMask;

  for (const ArchInfo &arch : Archs) {
    if (arch.cpuType == cpuType && arch.cpuSubtype == subtype)
      return arch.name;
  }

  // Unusual subtypes of known CPUs: Apple's tools name them by the CPU.
  if (cpuType == CPUTypeARM)
    return "arm";

  if (cpuType == CPUTypeX86)
    return "i386";

  if (cpuType == CPUTypePPC)
    return "ppc";

  if (cpuType == CPUTypePPC64)
    return "ppc64";

  // NXGetArchInfoFromCpuType() knows no name: Apple's codesign on macOS
  // 26 writes "(<cputype>:<subtype>)", such as "(16777228:12)" for the
  // arm64 slices with subtype 0x8000000c in Xcode 27.3.
  return "(" + std::to_string(cpuType) + ":" + std::to_string(subtype) + ")";
}

bool parseArchName(const std::string &name, uint32_t &cpuType,
                   uint32_t &cpuSubtype) {
  for (const ArchInfo &arch : Archs) {
    if (name == arch.name) {
      cpuType = arch.cpuType;
      cpuSubtype = arch.cpuSubtype;
      return true;
    }
  }

  return false;
}

bool readThinMagic(const uint8_t *data, size_t size, bool &is64,
                   bool &bigEndian) {
  if (size < 4)
    return false;

  const uint32_t be = util::readBE32(data);
  const uint32_t le = util::readLE32(data);

  if (be == Magic32 || be == Magic64) {
    is64 = be == Magic64;
    bigEndian = true;
    return true;
  }

  if (le == Magic32 || le == Magic64) {
    is64 = le == Magic64;
    bigEndian = false;
    return true;
  }

  return false;
}

uint32_t read32(const uint8_t *p, bool bigEndian) {
  return bigEndian ? util::readBE32(p) : util::readLE32(p);
}

uint64_t read64(const uint8_t *p, bool bigEndian) {
  return bigEndian ? util::readBE64(p) : util::readLE64(p);
}

void write32(uint8_t *p, uint32_t value, bool bigEndian) {
  if (bigEndian)
    util::writeBE32(p, value);
  else
    util::writeLE32(p, value);
}

void write64(uint8_t *p, uint64_t value, bool bigEndian) {
  if (bigEndian)
    util::writeBE64(p, value);
  else
    util::writeLE64(p, value);
}

std::string getPlatformName(uint32_t platform) {
  switch (platform) {
  case PlatformMacOS:
    return "macOS";
  case PlatformIOS:
    return "iOS";
  case PlatformTVOS:
    return "tvOS";
  case PlatformWatchOS:
    return "watchOS";
  case PlatformBridgeOS:
    return "bridgeOS";
  case PlatformMacCatalyst:
    return "Mac Catalyst";
  case PlatformIOSSimulator:
    return "iOS Simulator";
  case PlatformTVOSSimulator:
    return "tvOS Simulator";
  case PlatformWatchOSSimulator:
    return "watchOS Simulator";
  case PlatformDriverKit:
    return "DriverKit";
  case PlatformVisionOS:
    return "visionOS";
  case PlatformVisionOSSimulator:
    return "visionOS Simulator";
  default:
    return "platform " + std::to_string(platform);
  }
}

std::string formatVersion(uint32_t version) {
  std::string text = std::to_string(version >> 16) + "." +
                     std::to_string((version >> 8) & 0xff);

  if (version & 0xff)
    text += "." + std::to_string(version & 0xff);

  return text;
}

} // namespace macho
