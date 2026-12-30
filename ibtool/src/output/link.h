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

#ifndef OSXCROSS_IBTOOL_OUTPUT_LINK_H
#define OSXCROSS_IBTOOL_OUTPUT_LINK_H

// --link: compiled storyboards are copied into the folder of the
// application, their strings files into the folders of the languages.

#include <string>
#include <vector>

#include "common/base/util/publisher.h"

namespace output {

struct Linked {
  std::vector<util::Publisher::Folder> folders;
  std::vector<util::Publisher::File> files;
  std::vector<std::string> inputs; // every file that was read
};

// Reads the compiled storyboard at 'path' (absolute) for the folder
// 'directory' (absolute). It stays in an ".lproj" folder of the same name.
bool addLinked(const std::string &path, const std::string &directory,
               Linked &linked, std::string &error);

} // namespace output

#endif // OSXCROSS_IBTOOL_OUTPUT_LINK_H
