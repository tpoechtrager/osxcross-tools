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


#ifndef PKGUTIL_LSBOM_LSBOM_H
#define PKGUTIL_LSBOM_LSBOM_H

// The program lsbom: lists the Bom files of installer packages with the
// options and the output of Apple's tool.

#include <ostream>
#include <string>
#include <vector>

namespace lsbom {

// Returns the exit status. Unlike Apple's tool, it is 1 for a file that
// cannot be read.
int run(const std::vector<std::string> &args, std::ostream &out,
        std::ostream &err);

} // namespace lsbom

#endif // PKGUTIL_LSBOM_LSBOM_H
