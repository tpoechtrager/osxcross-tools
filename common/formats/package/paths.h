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

#ifndef OSXCROSS_COMMON_FORMATS_PACKAGE_PATHS_H
#define OSXCROSS_COMMON_FORMATS_PACKAGE_PATHS_H

// The checks of the folders a package is made from and of the path it is
// written to. The programs word the messages.

#include <string>

namespace package {

// The directory that holds 'output', in which temporary files are made.
std::string getOutputDirectory(const std::string &output);

enum OutputCheck {
  OUTPUT_USABLE,
  OUTPUT_WITHOUT_DIRECTORY, // getOutputDirectory() is not a directory
  OUTPUT_IS_DIRECTORY,
  OUTPUT_IS_SYMLINK
};

OutputCheck checkOutputPath(const std::string &output);

enum FolderCheck {
  FOLDER_USABLE,
  FOLDER_UNSUPPORTED, // this system has no executable bit
  FOLDER_MISSING,
  FOLDER_NOT_DIRECTORY,
  FOLDER_HOLDS_OUTPUT // the package would be written into it
};

FolderCheck checkPackedFolder(const std::string &folder,
                              const std::string &output);

} // namespace package

#endif // OSXCROSS_COMMON_FORMATS_PACKAGE_PATHS_H
