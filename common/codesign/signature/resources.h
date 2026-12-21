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

#ifndef OSXCROSS_COMMON_CODESIGN_SIGNATURE_RESOURCES_H
#define OSXCROSS_COMMON_CODESIGN_SIGNATURE_RESOURCES_H

#include <map>
#include <string>

#include "common/base/util/bytes.h"

namespace signature {

struct ResourceSeal {
  std::string digest; // raw SHA-256 or SHA-1 bytes for a file
  std::string target; // literal target of a symlink
  bool symlink = false;
  // A non-link with an empty digest denotes unsupported nested code.
};

typedef std::map<std::string, ResourceSeal> ResourceSeals;

// Reads files2 from CodeResources after the caller has checked its hash
// against the CodeDirectory. Preserves all relative paths, including
// optional entries. Does not interpret rules2. Rejects duplicate paths and
// ambiguous seals, leaving 'seals' empty on failure and setting 'error'.
bool parseResourceSeals(const util::Bytes &resources, ResourceSeals &seals,
                        std::string &error);

} // namespace signature

#endif // OSXCROSS_COMMON_CODESIGN_SIGNATURE_RESOURCES_H
