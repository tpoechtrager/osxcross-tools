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
 *  exception for OpenSSL; see hdiutil/COPYING.                       *
 ***********************************************************************/

#ifndef OSXCROSS_HDIUTIL_PROGRAM_OPTIONS_H
#define OSXCROSS_HDIUTIL_PROGRAM_OPTIONS_H

#include <cstdint>
#include <string>
#include <vector>

#include "convert/convert.h"
#include "create/create.h"

namespace program {

enum OptionResult {
  OPTIONS_OK,
  // The command line is wrong; the usage is printed after the message.
  OPTIONS_USAGE,
  // An option or a value cannot be used: "create failed - <message>".
  OPTIONS_FAILED
};

// Parses the arguments after "create". 'warnings' are printed also if the
// parsing succeeds.
OptionResult parseCreateOptions(const std::vector<std::string> &args,
                                create::Options &options,
                                std::vector<std::string> &warnings,
                                std::string &message);

// The same for the arguments after "convert".
OptionResult parseConvertOptions(const std::vector<std::string> &args,
                                 convert::Options &options,
                                 std::vector<std::string> &warnings,
                                 std::string &message);

} // namespace program

#endif // OSXCROSS_HDIUTIL_PROGRAM_OPTIONS_H
