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

#include "dmg/dmg.h"

#include <algorithm>

#include "common/base/udif/trailer.h"
#include "dmg/encrypted.h"

namespace dmg {

namespace {

constexpr uint32_t Version = 4;
constexpr size_t MinimumDataSize = 8;

bool readTrailer(const Source &source, util::Bytes &trailer) {
  if (source.getSize() < udif::TrailerSize + MinimumDataSize)
    return false;

  trailer.resize(udif::TrailerSize);
  return source.read(source.getSize() - udif::TrailerSize, trailer.data(),
                     trailer.size()) &&
         udif::hasMagic(trailer.data()) &&
         udif::getVersion(trailer.data()) == Version;
}

} // unnamed namespace

bool MemorySource::read(uint64_t offset, uint8_t *buffer, size_t size) const {
  if (offset > data.size() || size > data.size() - offset)
    return false;

  std::copy(data.begin() + static_cast<ptrdiff_t>(offset),
            data.begin() + static_cast<ptrdiff_t>(offset + size), buffer);
  return true;
}

bool FileSource::open(const std::string &file) {
  platform::FileInfo info;

  // The type comes first, as opening a FIFO would wait for a writer.
  if (!platform::getFileInfo(file, /*followLinks=*/true, info) ||
      info.type != platform::FILE_REGULAR || !reader.open(file))
    return false;

  path = file;
  modificationTime = info.modificationTime;
  return true;
}

bool FileSource::read(uint64_t offset, uint8_t *buffer, size_t size) const {
  size_t count;
  return reader.read(offset, buffer, size, count) && count == size;
}

bool FileSource::isUnchanged() const {
  platform::FileInfo info;
  return platform::getFileInfo(path, /*followLinks=*/true, info) &&
         info.size == reader.getSize() &&
         info.modificationTime == modificationTime;
}

bool isDiskImage(const util::Bytes &data) {
  return isDiskImage(MemorySource(data));
}

bool isDiskImage(const Source &source) {
  util::Bytes trailer;
  return readTrailer(source, trailer) || isEncryptedImage(source);
}

const char *getFormatName(const Image &image) {
  return image.encrypted ? "encrypted disk image" : "disk image";
}

bool parseImage(const util::Bytes &data, Image &image, std::string &error) {
  return parseImage(MemorySource(data), image, error);
}

bool parseImage(const Source &source, Image &image, std::string &error) {
  util::Bytes trailer;

  // As Apple's codesign, the trailer comes first.
  if (!readTrailer(source, trailer)) {
    if (isEncryptedImage(source))
      return parseEncryptedImage(source, image, error);

    error = "not a disk image";
    return false;
  }

  const uint64_t trailerOffset = source.getSize() - udif::TrailerSize;
  const uint64_t offset = udif::getSignatureOffset(trailer.data());
  const uint64_t length = udif::getSignatureLength(trailer.data());
  Image result;

  // Apple's codesign also takes the offset of an image without a
  // signature as the end of its data, and cuts it there when it signs.
  result.dataEnd = offset ? offset : trailerOffset;
  result.signatureOffset = result.dataEnd;
  result.signatureSize = length;

  if (result.dataEnd > trailerOffset ||
      (length && length != trailerOffset - result.dataEnd)) {
    error = "the signature does not end at the trailer";
    return false;
  }

  uint8_t start[8];

  if (length &&
      (length < 12 || !source.read(result.dataEnd, start, sizeof(start)) ||
       util::readBE32(start) != blob::MagicEmbeddedSignature ||
       util::readBE32(start + 4) != length)) {
    error = "the signature is not a SuperBlob of its length";
    return false;
  }

  result.repSpecific = std::move(trailer);
  udif::setSignatureOffset(result.repSpecific.data(), result.dataEnd);
  udif::setSignatureLength(result.repSpecific.data(), 0);
  image = result;
  return true;
}

bool readDiskImageSignature(const util::Bytes &data, const Image &image,
                            signature::EmbeddedSignature &signature,
                            std::string &error) {
  return readDiskImageSignature(MemorySource(data), image, signature, error);
}

bool readDiskImageSignature(const Source &source, const Image &image,
                            signature::EmbeddedSignature &signature,
                            std::string &error) {
  if (!image.signatureSize) {
    error = "code object is not signed at all";
    return false;
  }

  util::Bytes blob(static_cast<size_t>(image.signatureSize));

  if (!source.read(image.signatureOffset, blob.data(), blob.size())) {
    error = "cannot read the signature";
    return false;
  }

  return signature::parseEmbeddedSignature(blob.data(), blob.size(),
                                           signature, error);
}

util::Bytes makeTrailer(const Image &image, size_t signatureSize) {
  util::Bytes trailer = image.repSpecific;
  udif::setSignatureLength(trailer.data(), signatureSize);
  return trailer;
}

util::Bytes assemble(const util::Bytes &data, const Image &image,
                     const util::Bytes &signature) {
  util::Bytes out(data.begin(),
                  data.begin() + static_cast<ptrdiff_t>(image.dataEnd));
  out.insert(out.end(), signature.begin(), signature.end());
  const util::Bytes trailer = makeTrailer(image, signature.size());
  out.insert(out.end(), trailer.begin(), trailer.end());
  return out;
}

} // namespace dmg
