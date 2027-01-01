/***********************************************************************
 *  OSXCross tools                                                     *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-or-later                          *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  as published by the Free Software Foundation; either version 2     *
 *  or (at your option) any later version; see macho-run/COPYING.      *
 ***********************************************************************/

#ifndef OSXCROSS_MACHO_RUN_MACHO_STATIC_POINTERS_H
#define OSXCROSS_MACHO_RUN_MACHO_STATIC_POINTERS_H

// The pointers of arm64e images that no dyld fixes up.

#include "cpu/memory.h"

// The pointers of the static arm64e image D, which loadMacho has mapped: ld64
// links them into chains with -threaded_starts_section. Nothing to do for other
// images.
//
// hasStaticPointers: the section with the starts of the chains exists.
bool hasStaticPointers(const Bytes &d);
void fixStaticPointers(Memory &mem, const Bytes &d, const std::string &path);

// Sign as function pointers what the linker leaves unsigned in the arm64e image
// D and dyld signs: the first word of the thread-local descriptors, and the
// initializers and terminators, some of which have other signatures in the
// file. Their slots are bound already.
void signFunctionTables(Memory &mem, const Bytes &d, uint64_t slide);

#endif // OSXCROSS_MACHO_RUN_MACHO_STATIC_POINTERS_H
