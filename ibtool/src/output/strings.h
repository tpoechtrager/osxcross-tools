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

#ifndef OSXCROSS_IBTOOL_OUTPUT_STRINGS_H
#define OSXCROSS_IBTOOL_OUTPUT_STRINGS_H

// The companion strings files of --companion-strings-file.

#include <string>
#include <vector>

namespace output {

struct StringsFile {
  std::string language;
  std::string path; // absolute
};

// "<language>:<path>"; the language has to be a file name.
bool parseStringsArgument(const std::string &argument, StringsFile &file);

// The dictionary of StringsFiles.plist: language to path of the source, as a
// binary property list.
std::string writeStringsList(const std::vector<StringsFile> &files);

// The dictionary of StringsFiles.plist. False if it is damaged.
bool readStringsList(const std::string &data, std::vector<StringsFile> &files);

} // namespace output

#endif // OSXCROSS_IBTOOL_OUTPUT_STRINGS_H
