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
#include "test-framework/test.h"

// The names are those of lipo -archs and of the -arch option of Apple's
// compilers.
TEST("architecture names") {
  const char *names[] = {"x86_64", "x86_64h", "i386",   "arm64",  "arm64e",
                         "arm64_32", "armv7", "armv7s", "armv7k", "armv6",
                         "ppc", "ppc750", "ppc7400", "ppc7450", "ppc970",
                         "ppc64", "ppc970-64"};

  for (const char *name : names) {
    ut::Context context(name);
    uint32_t cpuType = 0, cpuSubtype = 0;
    REQUIRE(macho::parseArchName(name, cpuType, cpuSubtype));
    CHECK_EQ(macho::getArchName(cpuType, cpuSubtype), name);
  }

  // The capability bits of arm64e do not change the name.
  CHECK_EQ(macho::getArchName(0x0100000c, 0x80000002), "arm64e");
  CHECK_EQ(macho::getArchName(12, 99), "arm");
  CHECK_EQ(macho::getArchName(99, 0), "(99:0)");
  CHECK_EQ(macho::getArchName(0x0100000c, 0x8000000c), "(16777228:12)");

  // <mach/machine.h>: CPU_TYPE_POWERPC is 18, CPU_TYPE_POWERPC64 adds
  // CPU_ARCH_ABI64, CPU_SUBTYPE_POWERPC_970 is 100.
  uint32_t cpuType = 0, cpuSubtype = 1;
  REQUIRE(macho::parseArchName("ppc", cpuType, cpuSubtype));
  CHECK_EQ(cpuType, 18u);
  CHECK_EQ(cpuSubtype, 0u);
  REQUIRE(macho::parseArchName("ppc64", cpuType, cpuSubtype));
  CHECK_EQ(cpuType, 0x01000012u);
  CHECK_EQ(cpuSubtype, 0u);
  REQUIRE(macho::parseArchName("ppc970-64", cpuType, cpuSubtype));
  CHECK_EQ(cpuType, 0x01000012u);
  CHECK_EQ(cpuSubtype, 100u);

  // Subtypes without a name of their own, such as the 603, are "ppc".
  CHECK_EQ(macho::getArchName(18, 3), "ppc");
  CHECK_EQ(macho::getArchName(0x01000012, 5), "ppc64");
  CHECK(!macho::parseArchName("ppc603", cpuType, cpuSubtype));
}

TEST("the magic of a thin file gives its width and byte order") {
  struct Case {
    const char *name;
    util::Bytes bytes;
    bool valid;
    bool is64;
    bool bigEndian;
  };

  const Case cases[] = {
      {"32-bit little-endian", {0xce, 0xfa, 0xed, 0xfe}, true, false, false},
      {"64-bit little-endian", {0xcf, 0xfa, 0xed, 0xfe}, true, true, false},
      {"32-bit big-endian", {0xfe, 0xed, 0xfa, 0xce}, true, false, true},
      {"64-bit big-endian", {0xfe, 0xed, 0xfa, 0xcf}, true, true, true},
      {"universal", {0xca, 0xfe, 0xba, 0xbe}, false, false, false},
      {"mixed order", {0xce, 0xfa, 0xed, 0xfa}, false, false, false},
      {"truncated", {0xfe, 0xed, 0xfa}, false, false, false},
      {"empty", {}, false, false, false},
  };

  for (const Case &c : cases) {
    ut::Context context(c.name);
    bool is64 = !c.is64, bigEndian = !c.bigEndian;
    CHECK_EQ(macho::readThinMagic(c.bytes.data(), c.bytes.size(), is64,
                                  bigEndian),
             c.valid);

    if (c.valid) {
      CHECK_EQ(is64, c.is64);
      CHECK_EQ(bigEndian, c.bigEndian);
    }
  }
}

TEST("fields are read and written in the byte order of the file") {
  const uint8_t bytes[8] = {0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08};
  CHECK_EQ(macho::read32(bytes, true), 0x01020304u);
  CHECK_EQ(macho::read32(bytes, false), 0x04030201u);
  CHECK_EQ(macho::read64(bytes, true), 0x0102030405060708ull);
  CHECK_EQ(macho::read64(bytes, false), 0x0807060504030201ull);

  uint8_t out[8] = {};
  macho::write32(out, 0xa1b2c3d4, true);
  CHECK(out[0] == 0xa1 && out[1] == 0xb2 && out[2] == 0xc3 && out[3] == 0xd4);
  macho::write32(out, 0xa1b2c3d4, false);
  CHECK(out[0] == 0xd4 && out[1] == 0xc3 && out[2] == 0xb2 && out[3] == 0xa1);
  macho::write64(out, 0x1122334455667788ull, true);
  CHECK(out[0] == 0x11 && out[3] == 0x44 && out[7] == 0x88);
  macho::write64(out, 0x1122334455667788ull, false);
  CHECK(out[0] == 0x88 && out[3] == 0x55 && out[7] == 0x11);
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
