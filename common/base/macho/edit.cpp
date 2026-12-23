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

#include "common/base/macho/edit.h"

#include "common/base/macho/image.h"
#include "common/base/macho/macho.h"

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

// Apple's codesign rounds the size of __LINKEDIT in memory to 16 KiB when
// it makes room for a signature, whatever the page size of the CPU.
constexpr uint64_t LinkeditAlignment = 0x4000;

void setLinkeditSize(util::Bytes &slice, const Image &image,
                     const Segment &linkedit, uint64_t fileSize,
                     uint64_t vmSize) {
  uint8_t *p = slice.data() + linkedit.commandOffset;
  const bool be = image.bigEndian;

  if (image.is64) {
    write64(p + 32, vmSize, be);
    write64(p + 48, fileSize, be);
  } else {
    write32(p + 28, static_cast<uint32_t>(vmSize), be);
    write32(p + 36, static_cast<uint32_t>(fileSize), be);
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

bool locateSignature(const util::Bytes &slice, const Image &image,
                     const Segment *&linkedit, uint32_t &offset,
                     std::string &error) {
  if (image.hasSignature) {
    if (!checkSignatureAtEnd(slice, image, linkedit, error))
      return false;

    offset = image.signatureOffset;
    return true;
  }

  linkedit = findLinkedit(image, slice.size(), error);

  if (!linkedit)
    return false;

  const size_t commandsEnd = image.headerSize + image.commandsSize;

  if (commandsEnd + LinkeditDataCommandSize > image.firstContentOffset) {
    error = "there is no room for LC_CODE_SIGNATURE after the load "
            "commands; link with -Wl,-headerpad,0x100 or more";
    return false;
  }

  return getAppendedOffset(slice.size(), offset, error);
}

} // unnamed namespace

bool getAppendedOffset(uint64_t size, uint32_t &offset, std::string &error) {
  const uint64_t aligned = util::alignUp(size, 16);

  if (aligned < size || aligned > 0xffffffffu) {
    error = "the file is too large for a code signature";
    return false;
  }

  offset = static_cast<uint32_t>(aligned);
  return true;
}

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

  // Apple's codesign also drops the padding of up to 12 bytes between the
  // string table and the signature, which aligned the signature to 16
  // bytes. It leaves the size in memory as it is.
  uint64_t end = image.signatureOffset;

  if (image.stringTableEnd && image.stringTableEnd < end &&
      end <= image.stringTableEnd + 12 &&
      image.stringTableEnd >= linkedit->fileOffset)
    end = image.stringTableEnd;

  setLinkeditSize(slice, image, *linkedit, end - linkedit->fileOffset,
                  linkedit->vmSize);
  slice.resize(end);

  const size_t commandsEnd = image.headerSize + image.commandsSize;
  const size_t pos = image.signatureCommandOffset;
  const uint32_t size = read32(slice.data() + pos + 4, image.bigEndian);
  slice.erase(slice.begin() + static_cast<ptrdiff_t>(pos),
              slice.begin() + static_cast<ptrdiff_t>(pos + size));
  slice.insert(slice.begin() + static_cast<ptrdiff_t>(commandsEnd - size),
               size, 0);
  write32(slice.data() + 16, image.commandCount - 1, image.bigEndian);
  write32(slice.data() + 20, image.commandsSize - size, image.bigEndian);
  return true;
}

bool getSignatureOffset(const util::Bytes &slice, const Image &image,
                        uint32_t &offset, std::string &error) {
  const Segment *linkedit = nullptr;
  return locateSignature(slice, image, linkedit, offset, error);
}

bool reserveSignature(util::Bytes &slice, uint32_t size, uint32_t &offset,
                      std::string &error) {
  Image image;
  const Segment *linkedit = nullptr;

  if (!parseImage(slice, image, error))
    return false;

  if (!locateSignature(slice, image, linkedit, offset, error))
    return false;

  if (uint64_t(offset) + size > 0xffffffffu) {
    error = "the file is too large for a code signature";
    return false;
  }

  const uint64_t fileSize = uint64_t(offset) + size - linkedit->fileOffset;
  setLinkeditSize(slice, image, *linkedit, fileSize,
                  util::alignUp(fileSize, LinkeditAlignment));
  // Reserve the final size, so that the vector does not double its buffer.
  slice.reserve(uint64_t(offset) + size);
  // Apple's codesign keeps the bytes of an old signature where the new
  // one does not overwrite them.
  if (!image.hasSignature)
    slice.resize(offset);

  slice.resize(uint64_t(offset) + size, 0);

  size_t pos = image.signatureCommandOffset;

  if (!image.hasSignature) {
    pos = image.headerSize + image.commandsSize;
    write32(slice.data() + pos, LCCodeSignature, image.bigEndian);
    write32(slice.data() + pos + 4, LinkeditDataCommandSize, image.bigEndian);
    write32(slice.data() + 16, image.commandCount + 1, image.bigEndian);
    write32(slice.data() + 20, image.commandsSize + LinkeditDataCommandSize,
            image.bigEndian);
  }

  write32(slice.data() + pos + 8, offset, image.bigEndian);
  write32(slice.data() + pos + 12, size, image.bigEndian);
  return true;
}

} // namespace macho
