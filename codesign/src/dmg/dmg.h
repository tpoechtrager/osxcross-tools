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

// Disk images as codesign sees them: Apple's UDIF format (.dmg, see
// common/codesign/dmg/) and the encrypted images of hdiutil (see
// encrypted.h). codesign does not read the rest of the image, so the
// compression of the image does not matter.

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "common/base/util/bytes.h"
#include "common/codesign/dmg/image.h"
#include "common/codesign/signature/embedded.h"

namespace dmg {

// True for data that Apple's codesign takes as a disk image: the trailer of
// UDIF (DiskImageRep::candidate()), with the magic "koly" and version 4 at
// the end and at least 8 bytes before it (measured with Apple's codesign on
// macOS 26, which signs smaller files as plain files), or the header of an
// encrypted image.
bool isDiskImage(const util::Bytes &data);
bool isDiskImage(const Source &source);

// "disk image" or "encrypted disk image", as Apple's codesign shows it.
const char *getFormatName(const Image &image);

// Reads the trailer or the header of a disk image. Fails for a UDIF image
// whose signature fields do not describe a SuperBlob of an embedded
// signature right before the trailer, and for the errors of
// parseEncryptedImage() (Apple's codesign: "disk image format unrecognized,
// invalid, or unsuitable").
bool parseImage(const util::Bytes &data, Image &image, std::string &error);
bool parseImage(const Source &source, Image &image, std::string &error);

// UDIF: the data of the image up to image.dataEnd, 'signature' and the
// trailer with the offset and the length of the signature.
util::Bytes assemble(const util::Bytes &data, const Image &image,
                     const util::Bytes &signature);

} // namespace dmg

#endif // OSXCROSS_CODESIGN_DMG_DMG_H
