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


#ifndef OSXCROSS_COMMON_FORMATS_PACKAGE_SCRIPTS_H
#define OSXCROSS_COMMON_FORMATS_PACKAGE_SCRIPTS_H

// The Scripts member of a package: a gzip compressed cpio archive of "." and
// "./...", in one gzip member, as Apple's pkgutil and pkgbuild write it.

#include <cstdint>
#include <string>
#include <vector>

#include "common/formats/package/tree.h"

namespace package {

// Apple's pkgutil reads only one gzip member of a Scripts archive, which is
// compressed in one piece in memory.
const uint64_t MaxScriptsBytes = 1u << 30;

// The TreeRules::accept of a Scripts folder: sockets are left out with a
// warning, FIFOs and devices are refused.
Decision acceptScriptsEntry(const Tree &tree, const Entry &entry,
                            std::string &reason);

// Packs the folder 'top' of the tree into 'packed'. The owner is 0:0, so that
// the same folder gives the same bytes for every user; the times are those of
// the files, cut to 'maxTime'. Fails for more than MaxScriptsBytes of files.
bool packScripts(const Tree &tree, size_t top, std::vector<uint8_t> &packed,
                 std::string &error, int64_t maxTime = INT64_MAX);

} // namespace package

#endif // OSXCROSS_COMMON_FORMATS_PACKAGE_SCRIPTS_H
