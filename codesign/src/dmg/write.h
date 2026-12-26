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

#ifndef OSXCROSS_CODESIGN_DMG_WRITE_H
#define OSXCROSS_CODESIGN_DMG_WRITE_H

// Writing a signature into a disk image without a copy of the image.

#include <functional>
#include <string>

#include "common/base/util/bytes.h"
#include "dmg/dmg.h"

namespace dmg {

// Puts 'signature' and the new trailer behind the data of the image at 'path',
// which 'source' has read and 'image' describes.
//
// The file is changed in place. A trailer of the image without a signature is
// written at the end of the file first, and cut off last, so that the file is
// an image with the same data at every moment: a process that is killed leaves
// an unsigned image that can be signed again. After an error the old file is
// restored.
//
// Apple's codesign refuses the file of a process that was killed in one of two
// short moments, although its data is complete: after the added trailer is
// written and before the old magic is removed, and after the new magic is
// written and before the file is cut.
//
// A file that FileUpdater refuses (more than one name, not writable, setuid,
// another user's, or with com.apple.cs.* attributes) is replaced by a new one
// as util::replaceFile() does, which needs room for a copy.
//
// For tests: 'onStep' is called after each step of the change in place, and
// false is an error.
bool writeSignature(const std::string &path, const FileSource &source,
                    const Image &image, const util::Bytes &signature,
                    std::string &error,
                    const std::function<bool(int step)> &onStep =
                        std::function<bool(int step)>());

} // namespace dmg

#endif // OSXCROSS_CODESIGN_DMG_WRITE_H
