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

#ifndef OSXCROSS_CODESIGN_SIGN_DMG_H
#define OSXCROSS_CODESIGN_SIGN_DMG_H

// Signing disk images in the layout of Apple's codesign on macOS 26 and 27:
// a CodeDirectory of version 0x20100 with one hash over the data (or one per
// page with --pagesize), SHA-256 by default, and the trailer of UDIF or the
// header of an encrypted image in special slot 6. Disk images take no runtime
// version, and entitlements only with --force-library-entitlements.

#include <string>

#include "common/base/util/bytes.h"
#include "dmg/dmg.h"
#include "sign/options.h"

namespace sign {

// Signs the disk image in 'data', which is replaced on success: the old
// signature is replaced if options.force allows it. UDIF: the signature and
// the trailer are written after the data. Encrypted: the signature goes into
// the header, and the size stays. 'fileName' is the name without
// directories, for the identifier. With options.external only the
// detached signature is returned in data.
bool signDiskImage(util::Bytes &data, const std::string &fileName,
                   const Options &options, std::string &error);

// The same without the image in memory: only returns the signature (a
// SuperBlob) of the image that 'image' describes.
bool makeDiskImageSignature(const dmg::Source &source, const dmg::Image &image,
                            const std::string &fileName,
                            const Options &options, util::Bytes &superBlob,
                            std::string &error);

} // namespace sign

#endif // OSXCROSS_CODESIGN_SIGN_DMG_H
