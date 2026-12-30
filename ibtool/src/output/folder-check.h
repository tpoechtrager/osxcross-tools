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

#ifndef OSXCROSS_IBTOOL_OUTPUT_FOLDER_CHECK_H
#define OSXCROSS_IBTOOL_OUTPUT_FOLDER_CHECK_H

// Which existing folders ibtool may replace or remove.

#include <string>

namespace output {

// Whether the folder has only what ibtool writes: files *.nib, Info.plist and
// StringsFiles.plist, and folders *.nib with files *.nib; a *.storyboardc
// needs the Info.plist of a storyboard. An empty folder passes, a link does
// not.
bool isCompiledFolder(const std::string &path, std::string &error);

// The check of a folder *.storyboardc that is linked: it must have the
// Info.plist of a storyboard.
bool isCompiledStoryboard(const std::string &path, std::string &error);

} // namespace output

#endif // OSXCROSS_IBTOOL_OUTPUT_FOLDER_CHECK_H
