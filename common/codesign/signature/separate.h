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

#ifndef OSXCROSS_COMMON_CODESIGN_SIGNATURE_SEPARATE_H
#define OSXCROSS_COMMON_CODESIGN_SIGNATURE_SEPARATE_H

// A signature whose blobs are stored one by one: in the files of
// _CodeSignature/ for a bundle whose code is not Mach-O, and in the extended
// attributes com.apple.cs.<name> of a single file that is not Mach-O. The names
// are those of CodeDirectory::canonicalSlotName(). CodeSignature is the CMS
// signature without a blob header, empty for ad-hoc signatures, and the
// alternate CodeDirectories are CodeRequirements-1, CodeRequirements-2, ...

#include <functional>
#include <string>
#include <vector>

#include "common/base/util/bytes.h"
#include "common/codesign/signature/embedded.h"

namespace signature {

struct SeparateBlob {
  std::string name;
  util::Bytes data;
};

// All names that a blob can have.
const std::vector<std::string> &getSeparateNames();

// Splits a SuperBlob. Fails if it has a slot without a name.
bool splitSignature(const util::Bytes &superBlob,
                    std::vector<SeparateBlob> &blobs, std::string &error);

// Reads the blobs as one signature. 'read' returns false for a name that does
// not exist.
bool joinSignature(
    const std::function<bool(const std::string &name, util::Bytes &data)> &read,
    EmbeddedSignature &embedded, std::string &error);

} // namespace signature

#endif // OSXCROSS_COMMON_CODESIGN_SIGNATURE_SEPARATE_H
