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
 *  exception for OpenSSL; see stapler/COPYING.                        *
 ***********************************************************************/

#ifndef OSXCROSS_STAPLER_PROGRAM_PROGRAM_H
#define OSXCROSS_STAPLER_PROGRAM_PROGRAM_H

#include <iosfwd>
#include <string>
#include <vector>

#include "item/item.h"

namespace program {

// Runs stapler with the arguments after the program name and returns its exit
// status. 'trust' is item::getAppleTrust() except in tests.
int run(const std::vector<std::string> &args, std::ostream &out,
        std::ostream &err, const item::Trust &trust);

} // namespace program

#endif // OSXCROSS_STAPLER_PROGRAM_PROGRAM_H
