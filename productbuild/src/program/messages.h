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
 *  exception for OpenSSL; see productbuild/COPYING.                   *
 ***********************************************************************/

#ifndef PRODUCTBUILD_PROGRAM_MESSAGES_H
#define PRODUCTBUILD_PROGRAM_MESSAGES_H

#include <ostream>
#include <string>

namespace program {

// Prints "productbuild: error: <message>" with the message as a sentence, as
// Apple's productbuild words it, and returns the exit code.
int fail(std::ostream &err, const std::string &message);

void warn(std::ostream &err, const std::string &message);

} // namespace program

#endif // PRODUCTBUILD_PROGRAM_MESSAGES_H
