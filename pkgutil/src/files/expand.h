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
 *  exception for OpenSSL; see pkgutil/COPYING.                        *
 ***********************************************************************/

#ifndef PKGUTIL_FILES_EXPAND_H
#define PKGUTIL_FILES_EXPAND_H

#include <cstdint>
#include <ostream>
#include <string>

#include "common/formats/extract/segments.h"

namespace files {

// "pkgutil --expand <package> <directory>" and, with 'full', "--expand-full".
// Writes the members of the package into a new directory: files and
// directories as the table has them, and the Scripts member (and with
// 'full' also the Payload member) as a directory with the tree of its cpio
// archive. The other members keep their decoded bytes, so Payload is the
// cpio archive without --expand-full. The directory must not exist.
//
// Differences from Apple's tool: hard links of a payload are written as
// copies, not as links; a failure leaves what was written. The messages are
// Apple's: "Could not open package for expansion: <package>" (status 1),
// "Error encountered while creating <directory>. Error 17: File exists" and,
// with 'full', "Could not unarchive <package> (The operation couldn’t be
// completed. File exists)" (with the typographic apostrophe).
//
// 'segmentSize' is that of a LargeSegmentedPayload (tests pass a small one).
int expandPackage(const std::string &path, const std::string &directory,
                  bool full, std::ostream &out, std::ostream &err,
                  uint64_t segmentSize = unpack::SegmentSize);

} // namespace files

#endif // PKGUTIL_FILES_EXPAND_H
