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

#include "common/base/macho/image.h"

#include <algorithm>

#include <cstddef>
#include <cstring>

#include "common/base/macho/macho.h"

namespace macho {

namespace {

// Section types without data in the file.
constexpr uint32_t SectionTypeMask = 0xff;
constexpr uint32_t SectionZeroFill = 0x1;
constexpr uint32_t SectionGBZeroFill = 0xc;
constexpr uint32_t SectionThreadLocalZeroFill = 0x12;

bool isZeroFill(uint32_t flags) {
  const uint32_t type = flags & SectionTypeMask;
  return type == SectionZeroFill || type == SectionGBZeroFill ||
         type == SectionThreadLocalZeroFill;
}

// A name of 16 bytes that is not terminated if it fills them.
std::string readName(const uint8_t *p) {
  size_t length = 0;

  while (length < 16 && p[length])
    ++length;

  return std::string(reinterpret_cast<const char *>(p), length);
}

bool parseSegment(const uint8_t *slice, size_t sliceSize, size_t pos,
                  uint32_t size, bool is64, bool be, Segment &segment,
                  std::string &error) {
  const uint8_t *p = slice + pos;
  const size_t headerSize = is64 ? 72 : 56;
  const size_t sectionSize = is64 ? 80 : 68;

  if (size < headerSize) {
    error = "a segment load command is truncated";
    return false;
  }

  segment.name = readName(p + 8);
  segment.commandOffset = pos;
  uint32_t sectionCount;

  if (is64) {
    segment.vmAddress = read64(p + 24, be);
    segment.vmSize = read64(p + 32, be);
    segment.fileOffset = read64(p + 40, be);
    segment.fileSize = read64(p + 48, be);
    sectionCount = read32(p + 64, be);
  } else {
    segment.vmAddress = read32(p + 24, be);
    segment.vmSize = read32(p + 28, be);
    segment.fileOffset = read32(p + 32, be);
    segment.fileSize = read32(p + 36, be);
    sectionCount = read32(p + 48, be);
  }

  if (segment.fileOffset > sliceSize ||
      segment.fileSize > sliceSize - segment.fileOffset) {
    error = "segment " + segment.name + " is outside of the file";
    return false;
  }

  if (sectionCount > (size - headerSize) / sectionSize) {
    error = "the sections of segment " + segment.name +
            " do not fit into its load command";
    return false;
  }

  for (uint32_t i = 0; i < sectionCount; ++i) {
    const uint8_t *s = p + headerSize + i * sectionSize;
    Section section;
    section.name = readName(s);

    if (is64) {
      section.address = read64(s + 32, be);
      section.size = read64(s + 40, be);
      section.offset = read32(s + 48, be);
      section.flags = read32(s + 64, be);
    } else {
      section.address = read32(s + 32, be);
      section.size = read32(s + 36, be);
      section.offset = read32(s + 40, be);
      section.flags = read32(s + 56, be);
    }

    if (isZeroFill(section.flags))
      section.offset = 0;

    segment.sections.push_back(section);
  }

  return true;
}

} // unnamed namespace

Image::Image()
    : is64(false), bigEndian(false), cpuType(0), cpuSubtype(0), fileType(0),
      flags(0), headerSize(0), commandCount(0), commandsSize(0),
      firstContentOffset(0), hasSignature(false), signatureCommandOffset(0),
      signatureOffset(0), signatureSize(0), stringTableEnd(0), hasUUID(false),
      uuid(), infoPlistOffset(0), infoPlistSize(0) {}

const Segment *Image::findSegment(const std::string &name) const {
  for (const Segment &segment : segments) {
    if (segment.name == name)
      return &segment;
  }

  return nullptr;
}

uint32_t Image::getPlatform() const {
  return buildVersions.empty() ? 0 : buildVersions.front().platform;
}

std::vector<uint32_t> getTargetPlatforms(const Image &image) {
  const bool intel =
      image.cpuType == CPUTypeX86 || image.cpuType == CPUTypeX8664;
  std::vector<uint32_t> platforms;

  for (const BuildVersion &version : image.buildVersions) {
    uint32_t platform = version.platform;

    if (intel) {
      if (platform == PlatformIOS)
        platform = PlatformIOSSimulator;
      else if (platform == PlatformTVOS)
        platform = PlatformTVOSSimulator;
      else if (platform == PlatformWatchOS)
        platform = PlatformWatchOSSimulator;
    }

    if (std::find(platforms.begin(), platforms.end(), platform) ==
        platforms.end())
      platforms.push_back(platform);
  }

  return platforms;
}

bool parseImage(const util::Bytes &slice, Image &image, std::string &error) {
  return parseImage(slice.data(), slice.size(), image, error);
}

bool parseImage(const uint8_t *slice, size_t sliceSize, Image &image,
                std::string &error) {
  Image result;
  size_t buildVersionCount = 0;

  if (sliceSize < 28) {
    error = "the Mach-O header is truncated";
    return false;
  }

  if (!readThinMagic(slice, sliceSize, result.is64,
                     result.bigEndian)) {
    error = "not a thin Mach-O file";
    return false;
  }

  const bool be = result.bigEndian;
  result.headerSize = result.is64 ? 32 : 28;

  if (sliceSize < result.headerSize) {
    error = "the Mach-O header is truncated";
    return false;
  }

  result.cpuType = read32(slice + 4, be);
  result.cpuSubtype = read32(slice + 8, be);
  result.fileType = read32(slice + 12, be);
  result.commandCount = read32(slice + 16, be);
  result.commandsSize = read32(slice + 20, be);
  result.flags = read32(slice + 24, be);

  if (result.commandsSize > sliceSize - result.headerSize) {
    error = "the load commands do not fit into the file";
    return false;
  }

  const size_t commandsEnd = result.headerSize + result.commandsSize;
  result.firstContentOffset = sliceSize;
  size_t pos = result.headerSize;

  for (uint32_t i = 0; i < result.commandCount; ++i) {
    if (commandsEnd - pos < 8) {
      error = "the load commands do not fit into their size";
      return false;
    }

    const uint32_t cmd = read32(slice + pos, be);
    const uint32_t size = read32(slice + pos + 4, be);
    const uint8_t *p = slice + pos;

    if (size < 8 || size > commandsEnd - pos || size % 4) {
      error = "load command " + std::to_string(i) + " has an invalid size";
      return false;
    }

    if (cmd == LCSegment || cmd == LCSegment64) {
      Segment segment;

      if (!parseSegment(slice, sliceSize, pos, size, cmd == LCSegment64, be,
                        segment, error))
        return false;

      // __TEXT starts at offset 0 with the header; its sections start
      // after the load commands.
      if (segment.fileOffset && segment.fileSize &&
          segment.fileOffset < result.firstContentOffset)
        result.firstContentOffset = segment.fileOffset;

      for (const Section &section : segment.sections) {
        if (section.offset && section.offset < result.firstContentOffset)
          result.firstContentOffset = section.offset;

        if (segment.name == "__TEXT" && section.name == "__info_plist" &&
            section.offset && section.offset <= sliceSize &&
            section.size <= sliceSize - section.offset) {
          result.infoPlistOffset = section.offset;
          result.infoPlistSize = section.size;
        }
      }

      result.segments.push_back(segment);
    } else if (cmd == LCCodeSignature) {
      if (size < LinkeditDataCommandSize) {
        error = "LC_CODE_SIGNATURE is truncated";
        return false;
      }

      if (result.hasSignature) {
        error = "more than one LC_CODE_SIGNATURE";
        return false;
      }

      result.hasSignature = true;
      result.signatureCommandOffset = pos;
      result.signatureOffset = read32(p + 8, be);
      result.signatureSize = read32(p + 12, be);

      if (result.signatureOffset > sliceSize ||
          result.signatureSize > sliceSize - result.signatureOffset) {
        error = "the code signature is outside of the file";
        return false;
      }
    } else if (cmd == LCSymtab && size >= 24) {
      result.stringTableEnd =
          uint64_t(read32(p + 16, be)) + read32(p + 20, be);
    } else if (cmd == LCUUID && size >= 24) {
      result.hasUUID = true;
      memcpy(result.uuid, p + 8, 16);
    } else if (cmd == LCBuildVersion && size >= 24) {
      BuildVersion version;
      version.platform = read32(p + 8, be);
      version.minOS = read32(p + 12, be);
      version.sdk = read32(p + 16, be);
      result.buildVersions.insert(
          result.buildVersions.begin() +
              static_cast<ptrdiff_t>(buildVersionCount++),
          version);
    } else if ((cmd == LCVersionMinMacOSX || cmd == LCVersionMinIPhoneOS ||
                cmd == LCVersionMinTVOS || cmd == LCVersionMinWatchOS) &&
               size >= 16) {
      BuildVersion version;
      version.platform = cmd == LCVersionMinMacOSX     ? PlatformMacOS
                         : cmd == LCVersionMinIPhoneOS ? PlatformIOS
                         : cmd == LCVersionMinTVOS     ? PlatformTVOS
                                                       : PlatformWatchOS;
      version.minOS = read32(p + 8, be);
      version.sdk = read32(p + 12, be);
      result.buildVersions.push_back(version);
    }

    pos += size;
  }

  image = result;
  return true;
}

} // namespace macho
