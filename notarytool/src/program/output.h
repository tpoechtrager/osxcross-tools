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
 *  exception for OpenSSL; see notarytool/COPYING.                     *
 ***********************************************************************/

#ifndef OSXCROSS_NOTARYTOOL_PROGRAM_OUTPUT_H
#define OSXCROSS_NOTARYTOOL_PROGRAM_OUTPUT_H

// Printing the result of "check".

#include <ostream>

#include "common/codesign/distribution/report.h"

namespace program {

// The findings of each rule together, with all files. Of what was not
// checked only a few files are named.
void printText(const distribution::Report &report, bool strict,
               std::ostream &out);

// One JSON object with every finding on its own, see docs/check.md.
void printJSON(const distribution::Report &report, bool strict,
               std::ostream &out);

// Whether there is nothing that counts as an error.
bool isAccepted(const distribution::Report &report, bool strict);

} // namespace program

#endif // OSXCROSS_NOTARYTOOL_PROGRAM_OUTPUT_H
