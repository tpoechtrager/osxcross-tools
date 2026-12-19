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
 *  exception for OpenSSL; see xc-unpack/COPYING.                      *
 ***********************************************************************/

#ifndef XC_UNPACK_PROGRAM_PROGRAM_H
#define XC_UNPACK_PROGRAM_PROGRAM_H

#include <string>
#include <vector>

#include "io/output.h"

namespace program {

// Runs the program with the arguments after the program name and returns the
// exit status (see handler::Status). The messages go to output.err as
// "xc-unpack: ...".
int run(const std::vector<std::string> &args, io::Output &output);

// The same with the standard streams.
int run(const std::vector<std::string> &args);

} // namespace program

#endif // XC_UNPACK_PROGRAM_PROGRAM_H
