/***********************************************************************
 *  OSXCross codesign                                                  *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see codesign/COPYING.                       *
 ***********************************************************************/

#include "macho/macho.h"

namespace macho {

namespace {

struct ArchInfo {
  const char *name;
  uint32_t cpuType;
  uint32_t cpuSubtype;
};

const ArchInfo Archs[] = {
    {"x86_64", CPUTypeX86_64, CPUSubtypeX86All},
    {"x86_64h", CPUTypeX86_64, CPUSubtypeX86_64H},
    {"i386", CPUTypeX86, CPUSubtypeX86All},
    {"arm64", CPUTypeARM64, CPUSubtypeARM64All},
    {"arm64e", CPUTypeARM64, CPUSubtypeARM64E},
    {"arm64_32", CPUTypeARM64_32, CPUSubtypeARM64_32V8},
    {"armv7", CPUTypeARM, CPUSubtypeARMV7},
    {"armv7s", CPUTypeARM, CPUSubtypeARMV7S},
    {"armv7k", CPUTypeARM, CPUSubtypeARMV7K},
    {"armv6", CPUTypeARM, CPUSubtypeARMV6},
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

  return "cputype " + std::to_string(cpuType) + " subtype " +
         std::to_string(subtype);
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

uint32_t getVMPageSize(uint32_t cpuType) {
  return cpuType == CPUTypeARM64 || cpuType == CPUTypeARM64_32 ? 0x4000
                                                               : 0x1000;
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
