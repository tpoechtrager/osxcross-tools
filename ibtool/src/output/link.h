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
#include "output/budget.h"

namespace output {

struct Linked {
  std::vector<util::Publisher::Folder> folders;
  std::vector<util::Publisher::File> files;
  // What a run must not replace or remove: the files that are read, and the
  // compiled storyboards with everything in them.
  std::vector<std::string> inputs;
  std::vector<std::string> protectedFolders;
  // What a run with the storyboards writes; a failed run removes it.
  std::vector<std::string> products;
  Budget budget;
};

// Reads the compiled storyboard at 'path' (absolute) for the folder
// 'directory' (absolute). It stays in an ".lproj" folder of the same name.
// After a failure, 'inputs' and the other lists of paths have what is known
// by then.
bool addLinked(const std::string &path, const std::string &directory,
               Linked &linked, std::string &error);

} // namespace output

#endif // OSXCROSS_IBTOOL_OUTPUT_LINK_H
