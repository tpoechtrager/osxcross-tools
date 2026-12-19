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

#ifndef OSXCROSS_CODESIGN_DMG_DMG_H
#define OSXCROSS_CODESIGN_DMG_DMG_H

// Disk images in Apple's UDIF format (.dmg) as code signing sees them.
// UDIF puts its header, the 512-byte "koly" trailer, at the end of the
// file. A signature goes between the data and the trailer, and two
// big-endian fields in the reserved space of the trailer record its
// offset and length (UDIFFileHeader in Apple's diskimagerep.cpp).
// codesign does not read the rest of the image, so the compression of the
// image does not matter. The layout of the trailer is in common/base/udif/. The
// signature in it is the embedded signature of signature/.

#include <cstddef>
#include <cstdint>
#include <string>

#include "common/base/util/bytes.h"
#include "common/codesign/signature/embedded.h"

namespace dmg {

// True for data that Apple's codesign takes as a disk image
// (DiskImageRep::candidate()): a trailer with the magic "koly" and version
// 4 at the end, and at least 8 bytes before it (measured with Apple's
// codesign on macOS 26, which signs smaller files as plain files).
bool isDiskImage(const util::Bytes &data);

struct Image {
  Image() : dataEnd(0), signatureSize(0) {}

  // The end of the data that the signature covers, where the signature
  // starts: the offset in the trailer, or the trailer if that is 0.
  uint64_t dataEnd;
  // 0 if the image is not signed.
  uint64_t signatureSize;
  // The trailer with dataEnd as the offset and 0 as the length of the
  // signature: what Apple's codesign hashes into special slot 6 and
  // identifies the image by.
  util::Bytes trailer;
};

// Reads the trailer of a disk image. Fails if the signature fields do not
// describe a SuperBlob of an embedded signature right before the trailer,
// as Apple's codesign does ("disk image format unrecognized, invalid, or
// unsuitable").
bool parseImage(const util::Bytes &data, Image &image, std::string &error);

// Reads the embedded signature of a signed disk image (the SuperBlob at
// image.dataEnd). Fails for an image that is not signed ("code object is not
// signed at all") and for a signature that does not parse.
bool readDiskImageSignature(const util::Bytes &data, const Image &image,
                            signature::EmbeddedSignature &signature,
                            std::string &error);

// The data of the image up to image.dataEnd, 'signature' and the trailer
// with the offset and the length of the signature.
util::Bytes assemble(const util::Bytes &data, const Image &image,
                     const util::Bytes &signature);

} // namespace dmg

#endif // OSXCROSS_CODESIGN_DMG_DMG_H
