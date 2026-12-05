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

#include "macho/edit.h"

#include "macho/image.h"
#include "macho/macho.h"

namespace macho {

namespace {

// __LINKEDIT, if it is the last segment in the file and ends at 'end'.
const Segment *findLinkedit(const Image &image, uint64_t end,
                            std::string &error) {
  const Segment *linkedit = image.findSegment("__LINKEDIT");

  if (!linkedit) {
    error = "the file has no __LINKEDIT segment";
    return nullptr;
  }

  for (const Segment &segment : image.segments) {
    if (&segment != linkedit && segment.fileSize &&
        segment.fileOffset >= linkedit->fileOffset) {
      error = "__LINKEDIT is not the last segment of the file";
      return nullptr;
    }
  }

  if (linkedit->fileOffset + linkedit->fileSize != end) {
    error = "__LINKEDIT does not end at the end of the file";
    return nullptr;
  }

  return linkedit;
}

// Sets the file size of __LINKEDIT. The size in memory is rounded up to a
// page if it was rounded before or does not cover the new size; ld64.lld
// writes an unrounded size, which the kernel rounds when it maps the file.
void setLinkeditSize(util::Bytes &slice, const Image &image,
                     const Segment &linkedit, uint64_t fileSize) {
  const uint64_t page = getVMPageSize(image.cpuType);
  uint64_t vmSize = linkedit.vmSize;

  if (vmSize == util::alignUp(linkedit.fileSize, page) || vmSize < fileSize)
    vmSize = util::alignUp(fileSize, page);

  uint8_t *p = slice.data() + linkedit.commandOffset;

  if (image.is64) {
    util::writeLE64(p + 32, vmSize);
    util::writeLE64(p + 48, fileSize);
  } else {
    util::writeLE32(p + 28, static_cast<uint32_t>(vmSize));
    util::writeLE32(p + 36, static_cast<uint32_t>(fileSize));
  }
}

bool checkSignatureAtEnd(const util::Bytes &slice, const Image &image,
                         const Segment *&linkedit, std::string &error) {
  const uint64_t end =
      uint64_t(image.signatureOffset) + image.signatureSize;

  if (end != slice.size()) {
    error = "the code signature is not at the end of the file";
    return false;
  }

  linkedit = findLinkedit(image, end, error);

  if (!linkedit)
    return false;

  if (image.signatureOffset < linkedit->fileOffset) {
    error = "the code signature is not in __LINKEDIT";
    return false;
  }

  return true;
}

} // unnamed namespace

bool removeSignature(util::Bytes &slice, std::string &error) {
  Image image;
  const Segment *linkedit = nullptr;

  if (!parseImage(slice, image, error))
    return false;

  if (!image.hasSignature) {
    error = "the file has no code signature";
    return false;
  }

  if (!checkSignatureAtEnd(slice, image, linkedit, error))
    return false;

  setLinkeditSize(slice, image, *linkedit,
                  image.signatureOffset - linkedit->fileOffset);
  slice.resize(image.signatureOffset);

  const size_t commandsEnd = image.headerSize + image.commandsSize;
  const size_t pos = image.signatureCommandOffset;
  const uint32_t size = util::readLE32(slice.data() + pos + 4);
  slice.erase(slice.begin() + static_cast<ptrdiff_t>(pos),
              slice.begin() + static_cast<ptrdiff_t>(pos + size));
  slice.insert(slice.begin() + static_cast<ptrdiff_t>(commandsEnd - size),
               size, 0);
  util::writeLE32(slice.data() + 16, image.commandCount - 1);
  util::writeLE32(slice.data() + 20, image.commandsSize - size);
  return true;
}

bool reserveSignature(util::Bytes &slice, uint32_t size, uint32_t &offset,
                      std::string &error) {
  Image image;
  const Segment *linkedit = nullptr;

  if (!parseImage(slice, image, error))
    return false;

  if (image.hasSignature) {
    if (!checkSignatureAtEnd(slice, image, linkedit, error))
      return false;

    offset = image.signatureOffset;
  } else {
    linkedit = findLinkedit(image, slice.size(), error);

    if (!linkedit)
      return false;

    const size_t commandsEnd = image.headerSize + image.commandsSize;

    if (commandsEnd + LinkeditDataCommandSize > image.firstContentOffset) {
      error = "there is no room for LC_CODE_SIGNATURE after the load "
              "commands; link with -Wl,-headerpad,0x100 or more";
      return false;
    }

    offset = static_cast<uint32_t>(util::alignUp(slice.size(), 16));
  }

  if (uint64_t(offset) + size > 0xffffffffu) {
    error = "the file is too large for a code signature";
    return false;
  }

  setLinkeditSize(slice, image, *linkedit,
                  uint64_t(offset) + size - linkedit->fileOffset);
  slice.resize(offset);
  slice.resize(uint64_t(offset) + size, 0);

  size_t pos = image.signatureCommandOffset;

  if (!image.hasSignature) {
    pos = image.headerSize + image.commandsSize;
    util::writeLE32(slice.data() + pos, LCCodeSignature);
    util::writeLE32(slice.data() + pos + 4, LinkeditDataCommandSize);
    util::writeLE32(slice.data() + 16, image.commandCount + 1);
    util::writeLE32(slice.data() + 20,
                    image.commandsSize + LinkeditDataCommandSize);
  }

  util::writeLE32(slice.data() + pos + 8, offset);
  util::writeLE32(slice.data() + pos + 12, size);
  return true;
}

} // namespace macho
