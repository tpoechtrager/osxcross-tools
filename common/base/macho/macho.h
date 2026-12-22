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

#ifndef OSXCROSS_COMMON_BASE_MACHO_MACHO_H
#define OSXCROSS_COMMON_BASE_MACHO_MACHO_H

// Constants of the Mach-O format (<mach-o/loader.h>, <mach-o/fat.h> and
// <mach/machine.h> in Apple's SDKs) and the names of architectures and
// platforms as Apple's tools print them.

#include <cstddef>
#include <cstdint>
#include <string>

namespace macho {

constexpr uint32_t MagicFat = 0xcafebabe;   // big-endian in the file
constexpr uint32_t MagicFat64 = 0xcafebabf; // big-endian in the file
// The magic of a thin file as a 32-bit number in the byte order of the
// file. A big-endian file (PowerPC) has the bytes fe ed fa ce, a
// little-endian one ce fa ed fe.
constexpr uint32_t Magic32 = 0xfeedface;
constexpr uint32_t Magic64 = 0xfeedfacf;

constexpr uint32_t CPUArchABI64 = 0x01000000;
constexpr uint32_t CPUArchABI6432 = 0x02000000;
constexpr uint32_t CPUTypeX86 = 7;
constexpr uint32_t CPUTypeX8664 = CPUTypeX86 | CPUArchABI64;
constexpr uint32_t CPUTypeARM = 12;
constexpr uint32_t CPUTypeARM64 = CPUTypeARM | CPUArchABI64;
constexpr uint32_t CPUTypeARM6432 = CPUTypeARM | CPUArchABI6432;
constexpr uint32_t CPUTypePPC = 18;
constexpr uint32_t CPUTypePPC64 = CPUTypePPC | CPUArchABI64;

// The low 24 bits of the CPU subtype name the variant; the high byte has
// capability bits (the pointer authentication ABI version on arm64e).
constexpr uint32_t CPUSubtypeMask = 0x00ffffff;
constexpr uint32_t CPUSubtypeX86All = 3;
constexpr uint32_t CPUSubtypeX8664H = 8;
constexpr uint32_t CPUSubtypeARMV6 = 6;
constexpr uint32_t CPUSubtypeARMV7 = 9;
constexpr uint32_t CPUSubtypeARMV7S = 11;
constexpr uint32_t CPUSubtypeARMV7K = 12;
constexpr uint32_t CPUSubtypeARM64All = 0;
constexpr uint32_t CPUSubtypeARM64E = 2;
constexpr uint32_t CPUSubtypeARM6432V8 = 1;
constexpr uint32_t CPUSubtypePPCAll = 0;
constexpr uint32_t CPUSubtypePPC750 = 9;
constexpr uint32_t CPUSubtypePPC7400 = 10;
constexpr uint32_t CPUSubtypePPC7450 = 11;
constexpr uint32_t CPUSubtypePPC970 = 100;

constexpr uint32_t FileTypeObject = 1;
constexpr uint32_t FileTypeExecute = 2;
constexpr uint32_t FileTypePreload = 5;
constexpr uint32_t FileTypeDylib = 6;
constexpr uint32_t FileTypeDylinker = 7;
constexpr uint32_t FileTypeBundle = 8;
constexpr uint32_t FileTypeDSYM = 10;
constexpr uint32_t FileTypeKextBundle = 11;
constexpr uint32_t FileTypeFileset = 12;

constexpr uint32_t LCReqDyld = 0x80000000;
constexpr uint32_t LCSegment = 0x1;
constexpr uint32_t LCSymtab = 0x2;
constexpr uint32_t LCIDDylib = 0xd;
constexpr uint32_t LCSegment64 = 0x19;
constexpr uint32_t LCUUID = 0x1b;
constexpr uint32_t LCCodeSignature = 0x1d;
constexpr uint32_t LCEncryptionInfo = 0x21;
constexpr uint32_t LCVersionMinMacOSX = 0x24;
constexpr uint32_t LCVersionMinIPhoneOS = 0x25;
constexpr uint32_t LCEncryptionInfo64 = 0x2c;
constexpr uint32_t LCVersionMinTVOS = 0x2f;
constexpr uint32_t LCVersionMinWatchOS = 0x30;
constexpr uint32_t LCBuildVersion = 0x32;

// The size of a linkedit_data_command such as LC_CODE_SIGNATURE.
constexpr uint32_t LinkeditDataCommandSize = 16;

// The platforms of LC_BUILD_VERSION.
constexpr uint32_t PlatformMacOS = 1;
constexpr uint32_t PlatformIOS = 2;
constexpr uint32_t PlatformTVOS = 3;
constexpr uint32_t PlatformWatchOS = 4;
constexpr uint32_t PlatformBridgeOS = 5;
constexpr uint32_t PlatformMacCatalyst = 6;
constexpr uint32_t PlatformIOSSimulator = 7;
constexpr uint32_t PlatformTVOSSimulator = 8;
constexpr uint32_t PlatformWatchOSSimulator = 9;
constexpr uint32_t PlatformDriverKit = 10;
constexpr uint32_t PlatformVisionOS = 11;
constexpr uint32_t PlatformVisionOSSimulator = 12;

// "x86_64", "x86_64h", "i386", "arm64", "arm64e", "arm64_32", "armv7",
// "armv7s", "armv7k", "armv6", "arm", "ppc", "ppc750", "ppc7400", "ppc7450",
// "ppc970", "ppc64", "ppc970-64"; otherwise "(<cputype>:<subtype>)" in
// decimal, without the capability bits of the subtype.
std::string getArchName(uint32_t cpuType, uint32_t cpuSubtype);

// The CPU type and subtype of an architecture name of getArchName(); false
// for an unknown name.
bool parseArchName(const std::string &name, uint32_t &cpuType,
                   uint32_t &cpuSubtype);

// Decodes the magic at the start of a thin Mach-O file: its width and byte
// order. False if 'size' is below 4 or the bytes are not one of the four
// magic numbers.
bool readThinMagic(const uint8_t *data, size_t size, bool &is64,
                   bool &bigEndian);

// Reads and writes a field in the byte order of a file.
uint32_t read32(const uint8_t *p, bool bigEndian);
uint64_t read64(const uint8_t *p, bool bigEndian);
void write32(uint8_t *p, uint32_t value, bool bigEndian);
void write64(uint8_t *p, uint64_t value, bool bigEndian);

// "macOS", "iOS", ..., or "platform <n>".
std::string getPlatformName(uint32_t platform);

// A version in the packed form of the load commands (xxxx.yy.zz) as
// "14.2.1", or "14.2" without a patch version.
std::string formatVersion(uint32_t version);

} // namespace macho

#endif // OSXCROSS_COMMON_BASE_MACHO_MACHO_H
