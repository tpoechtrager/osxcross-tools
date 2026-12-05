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

#include "framework/test.h"

// The names are those of lipo -archs and of the -arch option of Apple's
// compilers.
TEST("architecture names") {
  const char *names[] = {"x86_64", "x86_64h", "i386",   "arm64",  "arm64e",
                         "arm64_32", "armv7", "armv7s", "armv7k", "armv6"};

  for (const char *name : names) {
    ut::Context context(name);
    uint32_t cpuType = 0, cpuSubtype = 0;
    REQUIRE(macho::parseArchName(name, cpuType, cpuSubtype));
    CHECK_EQ(macho::getArchName(cpuType, cpuSubtype), name);
  }

  // The capability bits of arm64e do not change the name.
  CHECK_EQ(macho::getArchName(0x0100000c, 0x80000002), "arm64e");
  CHECK_EQ(macho::getArchName(12, 99), "arm");
  CHECK_EQ(macho::getArchName(18, 0), "cputype 18 subtype 0");

  uint32_t cpuType = 0, cpuSubtype = 0;
  CHECK(!macho::parseArchName("ppc", cpuType, cpuSubtype));
}

TEST("the page size of the virtual memory") {
  CHECK_EQ(macho::getVMPageSize(macho::CPUTypeARM64), 0x4000u);
  CHECK_EQ(macho::getVMPageSize(macho::CPUTypeARM64_32), 0x4000u);
  CHECK_EQ(macho::getVMPageSize(macho::CPUTypeARM), 0x1000u);
  CHECK_EQ(macho::getVMPageSize(macho::CPUTypeX86_64), 0x1000u);
}

TEST("platform names and versions") {
  CHECK_EQ(macho::getPlatformName(macho::PlatformMacOS), "macOS");
  CHECK_EQ(macho::getPlatformName(macho::PlatformVisionOSSimulator),
           "visionOS Simulator");
  CHECK_EQ(macho::getPlatformName(99), "platform 99");
  CHECK_EQ(macho::formatVersion(0x000e0201), "14.2.1");
  CHECK_EQ(macho::formatVersion(0x000a0900), "10.9");
  CHECK_EQ(macho::formatVersion(0x001a0000), "26.0");
}
