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
 *  exception for OpenSSL; see pkgbuild/COPYING.                       *
 ***********************************************************************/

#ifndef PKGBUILD_PROGRAM_MESSAGES_H
#define PKGBUILD_PROGRAM_MESSAGES_H

#include <ostream>
#include <string>

#include "common/formats/package/tree.h"

namespace program {

// Prints "pkgbuild: error: <message>" with the message as a sentence, as
// Apple's pkgbuild words it, and returns the exit code.
int fail(std::ostream &err, const std::string &message);

void printWarnings(const package::Tree &tree, std::ostream &err);

} // namespace program

#endif // PKGBUILD_PROGRAM_MESSAGES_H
