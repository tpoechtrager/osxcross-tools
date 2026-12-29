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

#ifndef OSXCROSS_DITTO_ARCHIVE_CREATE_H
#define OSXCROSS_DITTO_ARCHIVE_CREATE_H

// ditto -c: writes one source into a CPIO (odc) or a PKZip archive. The
// extended attributes go into AppleDouble files "._name". The archive appears
// at its destination only if everything went into it.

#include <ostream>

#include "program/console.h"
#include "program/options.h"

namespace archive {

// 'out' is the standard output, for the destination "-".
void createArchive(const program::Options &options, program::Console &console,
                   std::ostream &out);

} // namespace archive

#endif // OSXCROSS_DITTO_ARCHIVE_CREATE_H
