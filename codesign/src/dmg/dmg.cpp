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

#include "common/base/udif/trailer.h"
#include "dmg/encrypted.h"

namespace dmg {

bool isDiskImage(const util::Bytes &data) {
  return isDiskImage(MemorySource(data));
}

bool isDiskImage(const Source &source) {
  return hasUdifTrailer(source) || isEncryptedImage(source);
}

const char *getFormatName(const Image &image) {
  return image.encrypted ? "encrypted disk image" : "disk image";
}

bool parseImage(const util::Bytes &data, Image &image, std::string &error) {
  return parseImage(MemorySource(data), image, error);
}

bool parseImage(const Source &source, Image &image, std::string &error) {
  // As Apple's codesign, the trailer comes first.
  if (!hasUdifTrailer(source) && isEncryptedImage(source))
    return parseEncryptedImage(source, image, error);

  return parseUdifImage(source, image, error);
}

bool readDiskImageSignature(const util::Bytes &data, const Image &image,
                            signature::EmbeddedSignature &signature,
                            std::string &error) {
  return readDiskImageSignature(MemorySource(data), image, signature, error);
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
