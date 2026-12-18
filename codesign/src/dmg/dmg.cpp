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

#include "common/udif/trailer.h"

namespace dmg {

namespace {

constexpr uint32_t Version = 4;
constexpr size_t MinimumDataSize = 8;

} // unnamed namespace

bool isDiskImage(const util::Bytes &data) {
  if (data.size() < udif::TrailerSize + MinimumDataSize)
    return false;

  const uint8_t *trailer = data.data() + data.size() - udif::TrailerSize;
  return udif::hasMagic(trailer) && udif::getVersion(trailer) == Version;
}

bool parseImage(const util::Bytes &data, Image &image, std::string &error) {
  if (!isDiskImage(data)) {
    error = "not a disk image";
    return false;
  }

  const uint64_t trailerOffset = data.size() - udif::TrailerSize;
  const uint8_t *trailer = data.data() + trailerOffset;
  const uint64_t offset = udif::getSignatureOffset(trailer);
  const uint64_t length = udif::getSignatureLength(trailer);
  Image result;

  // Apple's codesign also takes the offset of an image without a
  // signature as the end of its data, and cuts it there when it signs.
  result.dataEnd = offset ? offset : trailerOffset;
  result.signatureSize = length;

  if (result.dataEnd > trailerOffset ||
      (length && length != trailerOffset - result.dataEnd)) {
    error = "the signature does not end at the trailer";
    return false;
  }

  if (length &&
      (length < 12 ||
       util::readBE32(data.data() + result.dataEnd) !=
           signature::MagicEmbeddedSignature ||
       util::readBE32(data.data() + result.dataEnd + 4) != length)) {
    error = "the signature is not a SuperBlob of its length";
    return false;
  }

  result.trailer.assign(data.begin() + static_cast<ptrdiff_t>(trailerOffset),
                        data.end());
  udif::setSignatureOffset(result.trailer.data(), result.dataEnd);
  udif::setSignatureLength(result.trailer.data(), 0);
  image = result;
  return true;
}

bool readDiskImageSignature(const util::Bytes &data, const Image &image,
                            signature::EmbeddedSignature &signature,
                            std::string &error) {
  if (!image.signatureSize) {
    error = "code object is not signed at all";
    return false;
  }

  return signature::parseEmbeddedSignature(data.data() + image.dataEnd,
                                           image.signatureSize, signature,
                                           error);
}

util::Bytes assemble(const util::Bytes &data, const Image &image,
                     const util::Bytes &signature) {
  util::Bytes out(data.begin(),
                  data.begin() + static_cast<ptrdiff_t>(image.dataEnd));
  out.insert(out.end(), signature.begin(), signature.end());
  const size_t trailer = out.size();
  out.insert(out.end(), image.trailer.begin(), image.trailer.end());
  udif::setSignatureLength(out.data() + trailer, signature.size());
  return out;
}

} // namespace dmg
