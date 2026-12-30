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

#ifndef OSXCROSS_COMMON_FORMATS_ARCHIVE_XAR_DATA_H
#define OSXCROSS_COMMON_FORMATS_ARCHIVE_XAR_DATA_H

// The heap data of an existing archive that goes into a new one: the ranges
// that the <data> and <ea> elements of its table refer to.

#include <cstdint>
#include <string>

#include "common/base/xml/element.h"
#include "common/formats/archive/source.h"
#include "common/formats/archive/xar.h"
#include "common/formats/archive/xar-writer.h"

namespace archive {

// Checks the ranges below 'element': they are inside 'input', whose heap
// starts at 'heapStart', none of them overlap, and their bytes match the
// archived checksums (SHA-1 or SHA-256). Any other element with an <offset>
// is refused, as it may be a range that would have to move. 'element' is not
// changed.
bool checkXarData(xml::Element &element, const Source &input,
                  uint64_t heapStart, std::string &error);

// The end of what the table of an opened package refers to in the file: the
// heap holds the checksum of the table, the signatures, the data and the
// attributes of the members. Only bytes behind 'end' are not part of the
// package. Fails for a reference that is not understood (any other element
// with an <offset>) and for one that goes beyond the file. 'reader' must
// have been opened with setKeepTable(true).
bool getXarHeapEnd(const XarReader &reader, uint64_t &end, std::string &error);

// Gives the checked ranges below 'element' places in 'writer', in the order
// of the old heap, and writes the new offsets into the table. 'input' must
// stay valid until the writer has written them.
void moveXarData(xml::Element &element, const Source &input,
                 uint64_t heapStart, XarWriter &writer);

} // namespace archive

#endif // OSXCROSS_COMMON_FORMATS_ARCHIVE_XAR_DATA_H
