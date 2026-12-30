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

#include "common/codesign/dmg/image.h"

#include <algorithm>
#include <cstring>
#include <set>
#include <utility>

#include "common/base/udif/trailer.h"
#include "common/codesign/signature/slots.h"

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

// A SuperBlob with exactly one entry, the ticket in its wrapper, and nothing
// else: 12 bytes of header, 8 of the index, the wrapper.
bool isTicketOnly(const Source &source, const Image &image) {
  uint8_t head[32];

  if (image.signatureSize < sizeof(head) ||
      !source.read(image.signatureOffset, head, sizeof(head)))
    return false;

  return util::readBE32(head + 8) == 1 &&
         util::readBE32(head + 12) == signature::SlotTicket &&
         util::readBE32(head + 16) == 20 &&
         util::readBE32(head + 20) == blob::MagicBlobWrapper &&
         util::readBE32(head + 24) == image.signatureSize - 20 &&
         memcmp(head + 28, "s8ch", 4) == 0;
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

bool hasUdifTrailer(const Source &source) {
  util::Bytes trailer;
  return readTrailer(source, trailer);
}

bool parseUdifImage(const Source &source, Image &image, std::string &error) {
  util::Bytes trailer;

  if (!readTrailer(source, trailer)) {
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

  result.ticketOnly = length && isTicketOnly(source, result);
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
  if (!image.signatureSize || image.ticketOnly) {
    error = "code object is not signed at all";
    return false;
  }

  if (image.signatureSize > MaxSignatureSize) {
    error = "the signature is too large";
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

bool readDiskImageBlobs(const Source &source, const Image &image,
                        std::vector<blob::Entry> &entries,
                        std::string &error) {
  entries.clear();

  if (!image.signatureSize)
    return true;

  if (image.signatureSize > MaxSignatureSize) {
    error = "the signature is too large";
    return false;
  }

  util::Bytes data(static_cast<size_t>(image.signatureSize));

  if (!source.read(image.signatureOffset, data.data(), data.size())) {
    error = "cannot read the signature";
    return false;
  }

  blob::Profile profile = blob::SuperBlobProfile;
  profile.exactLength = true;
  std::vector<blob::Entry> found;

  if (!blob::parseSuperBlob(data.data(), data.size(),
                            blob::MagicEmbeddedSignature, profile, found,
                            error))
    return false;

  // Where the blobs lie, in the order of their offsets.
  std::vector<std::pair<uint32_t, size_t> > ranges;
  std::set<uint32_t> types;

  for (size_t i = 0; i < found.size(); ++i) {
    ranges.push_back(std::make_pair(util::readBE32(&data[16 + 8 * i]),
                                    found[i].payload.size()));

    if (!types.insert(found[i].type).second) {
      error = "the signature has two entries of the same type";
      return false;
    }

    if ((found[i].type == signature::SlotSignature ||
         found[i].type == signature::SlotTicket) &&
        blob::getMagic(found[i].payload) != blob::MagicBlobWrapper) {
      error = "an entry of the signature has a wrong magic";
      return false;
    }
  }

  std::sort(ranges.begin(), ranges.end());
  uint64_t end = 12 + 8 * found.size();

  for (const std::pair<uint32_t, size_t> &range : ranges) {
    if (range.first != end) {
      error = "the signature has gaps or overlapping entries";
      return false;
    }

    end += range.second;
  }

  if (end != data.size()) {
    error = "the signature has unused bytes";
    return false;
  }

  entries.swap(found);
  return true;
}

util::Bytes makeTrailer(const Image &image, size_t signatureSize) {
  util::Bytes trailer = image.repSpecific;
  udif::setSignatureLength(trailer.data(), signatureSize);
  return trailer;
}

} // namespace dmg
