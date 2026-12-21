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

#ifndef OSXCROSS_COMMON_FORMATS_ARCHIVE_RANGE_H
#define OSXCROSS_COMMON_FORMATS_ARCHIVE_RANGE_H

// Operations on a range of a Source that do not depend on a format: copying
// it to a Sink and hashing it.

#include <string>

#include "common/formats/archive/source.h"
#include "common/formats/compress/sink.h"

namespace archive {

// Writes the bytes [offset, offset + size) of the source to the sink, in
// pieces of 1 MiB. False, with a reason, if reading or writing fails.
bool copyRange(const Source &source, uint64_t offset, uint64_t size,
               compress::Sink &sink, std::string &error);

// The digest of the bytes as lower case hexadecimal text, SHA-1 or SHA-256.
bool hashRange(const Source &source, uint64_t offset, uint64_t size,
               bool sha256, std::string &digest, std::string &error);

} // namespace archive

#endif // OSXCROSS_COMMON_FORMATS_ARCHIVE_RANGE_H
