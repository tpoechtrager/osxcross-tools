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
 *  exception for OpenSSL; see ibtool/COPYING.                         *
 ***********************************************************************/

#ifndef OSXCROSS_IBTOOL_PROGRAM_OPTIONS_H
#define OSXCROSS_IBTOOL_PROGRAM_OPTIONS_H

// The command line of Apple's ibtool, as far as it is supported.

#include <string>
#include <vector>

#include "output/strings.h"

namespace program {

enum Format { XML_FORMAT, BINARY_FORMAT, HUMAN_FORMAT };

struct Options {
  Options()
      : format(XML_FORMAT), version(false), errors(false), warnings(false),
        notices(false), activateCustomFonts(false) {}

  Format format;
  bool version, errors, warnings, notices;
  std::string compile;              // the NIB of a XIB
  std::string compilationDirectory; // for the folder of a storyboard
  std::string link;                 // the folder that --link copies into
  std::string partialPlist;
  bool activateCustomFonts; // --auto-activate-custom-fonts
  std::string module;
  std::string deployment; // as given
  std::vector<std::string> devices;
  std::string platform; // --platform, may be empty
  std::vector<output::StringsFile> strings;
  std::vector<std::string> inputs;
};

// False with the reason. The output format, --errors and so on are read from
// all arguments even then.
bool parseOptions(const std::vector<std::string> &args, Options &options,
                  std::string &error);

} // namespace program

#endif // OSXCROSS_IBTOOL_PROGRAM_OPTIONS_H
