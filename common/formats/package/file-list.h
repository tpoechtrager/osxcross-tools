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

#ifndef OSXCROSS_COMMON_FORMATS_PACKAGE_FILE_LIST_H
#define OSXCROSS_COMMON_FORMATS_PACKAGE_FILE_LIST_H

// Files that a run has to tell apart from others, such as those it has read,
// by device and file number. The output must not replace one of them, and the
// identity files of a signature do not go into a package.

#include <algorithm>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "common/base/platform/platform.h"

namespace package {

typedef std::vector<std::pair<uint64_t, uint64_t> > FileList;

// Adds the file or directory at 'path', following links. A missing one is
// left out.
inline void addFile(const std::string &path, FileList &files) {
  platform::FileInfo info;

  if (platform::getFileInfo(path, true, info))
    files.push_back(std::make_pair(info.device, info.file));
}

inline bool containsFile(const FileList &files, uint64_t device,
                         uint64_t file) {
  return std::find(files.begin(), files.end(), std::make_pair(device, file)) !=
         files.end();
}

} // namespace package

#endif // OSXCROSS_COMMON_FORMATS_PACKAGE_FILE_LIST_H
