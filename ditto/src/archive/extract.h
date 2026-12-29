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
 *  exception for OpenSSL; see ditto/COPYING.                         *
 ***********************************************************************/

#ifndef OSXCROSS_DITTO_ARCHIVE_EXTRACT_H
#define OSXCROSS_DITTO_ARCHIVE_EXTRACT_H

// ditto -x: extracts CPIO or PKZip archives into a directory with
// unpack::Extractor, which keeps everything inside of it. Each archive is
// checked as a whole before the first write. AppleDouble files of an entry of
// the same archive become the extended attributes of that entry.

#include <istream>

#include "program/console.h"
#include "program/options.h"

namespace archive {

// 'in' is the standard input, for the archive "-".
void extractArchives(const program::Options &options,
                     program::Console &console, std::istream &in);

} // namespace archive

#endif // OSXCROSS_DITTO_ARCHIVE_EXTRACT_H
