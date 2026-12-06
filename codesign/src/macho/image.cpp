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

#include "macho/image.h"

#include <cstring>

#include "macho/macho.h"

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

bool parseSegment(const util::Bytes &slice, size_t pos, uint32_t size,
                  bool is64, Segment &segment, std::string &error) {
  const uint8_t *p = slice.data() + pos;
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
    segment.vmAddress = util::readLE64(p + 24);
    segment.vmSize = util::readLE64(p + 32);
    segment.fileOffset = util::readLE64(p + 40);
    segment.fileSize = util::readLE64(p + 48);
    sectionCount = util::readLE32(p + 64);
  } else {
    segment.vmAddress = util::readLE32(p + 24);
    segment.vmSize = util::readLE32(p + 28);
    segment.fileOffset = util::readLE32(p + 32);
    segment.fileSize = util::readLE32(p + 36);
    sectionCount = util::readLE32(p + 48);
  }

  if (segment.fileOffset > slice.size() ||
      segment.fileSize > slice.size() - segment.fileOffset) {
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
      section.address = util::readLE64(s + 32);
      section.size = util::readLE64(s + 40);
      section.offset = util::readLE32(s + 48);
      section.flags = util::readLE32(s + 64);
    } else {
      section.address = util::readLE32(s + 32);
      section.size = util::readLE32(s + 36);
      section.offset = util::readLE32(s + 40);
      section.flags = util::readLE32(s + 56);
    }

    if (isZeroFill(section.flags))
      section.offset = 0;

    segment.sections.push_back(section);
  }

  return true;
}

} // unnamed namespace

Image::Image()
    : is64(false), cpuType(0), cpuSubtype(0), fileType(0), flags(0),
      headerSize(0), commandCount(0), commandsSize(0), firstContentOffset(0),
      hasSignature(false), signatureCommandOffset(0), signatureOffset(0),
      signatureSize(0), stringTableEnd(0), hasUUID(false), uuid(),
      infoPlistOffset(0),
      infoPlistSize(0) {}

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

bool parseImage(const util::Bytes &slice, Image &image, std::string &error) {
  Image result;

  if (slice.size() < 28) {
    error = "the Mach-O header is truncated";
    return false;
  }

  const uint32_t magic = util::readLE32(slice.data());

  if (magic != Magic32 && magic != Magic64) {
    error = util::readBE32(slice.data()) == Magic32 ||
                    util::readBE32(slice.data()) == Magic64
                ? "big-endian Mach-O files are not supported"
                : "not a thin Mach-O file";
    return false;
  }

  result.is64 = magic == Magic64;
  result.headerSize = result.is64 ? 32 : 28;

  if (slice.size() < result.headerSize) {
    error = "the Mach-O header is truncated";
    return false;
  }

  result.cpuType = util::readLE32(slice.data() + 4);
  result.cpuSubtype = util::readLE32(slice.data() + 8);
  result.fileType = util::readLE32(slice.data() + 12);
  result.commandCount = util::readLE32(slice.data() + 16);
  result.commandsSize = util::readLE32(slice.data() + 20);
  result.flags = util::readLE32(slice.data() + 24);

  if (result.commandsSize > slice.size() - result.headerSize) {
    error = "the load commands do not fit into the file";
    return false;
  }

  const size_t commandsEnd = result.headerSize + result.commandsSize;
  result.firstContentOffset = slice.size();
  size_t pos = result.headerSize;

  for (uint32_t i = 0; i < result.commandCount; ++i) {
    if (commandsEnd - pos < 8) {
      error = "the load commands do not fit into their size";
      return false;
    }

    const uint32_t cmd = util::readLE32(slice.data() + pos);
    const uint32_t size = util::readLE32(slice.data() + pos + 4);
    const uint8_t *p = slice.data() + pos;

    if (size < 8 || size > commandsEnd - pos || size % 4) {
      error = "load command " + std::to_string(i) + " has an invalid size";
      return false;
    }

    if (cmd == LCSegment || cmd == LCSegment64) {
      Segment segment;

      if (!parseSegment(slice, pos, size, cmd == LCSegment64, segment,
                        error))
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
            section.offset && section.offset <= slice.size() &&
            section.size <= slice.size() - section.offset) {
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

      result.hasSignature = true;
      result.signatureCommandOffset = pos;
      result.signatureOffset = util::readLE32(p + 8);
      result.signatureSize = util::readLE32(p + 12);

      if (result.signatureOffset > slice.size() ||
          result.signatureSize > slice.size() - result.signatureOffset) {
        error = "the code signature is outside of the file";
        return false;
      }
    } else if (cmd == LCSymtab && size >= 24) {
      result.stringTableEnd =
          uint64_t(util::readLE32(p + 16)) + util::readLE32(p + 20);
    } else if (cmd == LCUUID && size >= 24) {
      result.hasUUID = true;
      memcpy(result.uuid, p + 8, 16);
    } else if (cmd == LCBuildVersion && size >= 24) {
      BuildVersion version;
      version.platform = util::readLE32(p + 8);
      version.minOS = util::readLE32(p + 12);
      version.sdk = util::readLE32(p + 16);
      result.buildVersions.push_back(version);
    } else if ((cmd == LCVersionMinMacOSX || cmd == LCVersionMinIPhoneOS ||
                cmd == LCVersionMinTVOS || cmd == LCVersionMinWatchOS) &&
               size >= 16) {
      BuildVersion version;
      version.platform = cmd == LCVersionMinMacOSX     ? PlatformMacOS
                         : cmd == LCVersionMinIPhoneOS ? PlatformIOS
                         : cmd == LCVersionMinTVOS     ? PlatformTVOS
                                                       : PlatformWatchOS;
      version.minOS = util::readLE32(p + 8);
      version.sdk = util::readLE32(p + 12);
      result.buildVersions.push_back(version);
    }

    pos += size;
  }

  image = result;
  return true;
}

} // namespace macho
