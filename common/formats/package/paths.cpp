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

#include "common/formats/package/paths.h"

#include "common/base/platform/platform.h"
#include "common/base/util/file.h"

namespace package {

#ifndef _WIN32
namespace {

bool isSameFile(const platform::FileInfo &a, const platform::FileInfo &b) {
  return a.device == b.device && a.file == b.file;
}

// Whether 'directory' is 'root' or somewhere below it. The folders above are
// those of the real path, which never gets longer than the given one. One
// that cannot be examined counts as 'root', so that nothing is written.
bool isInside(const std::string &directory, const platform::FileInfo &root) {
  std::string path = platform::getRealPath(directory);

  for (;;) {
    platform::FileInfo info;

    if (!platform::getFileInfo(path, true, info) || isSameFile(info, root))
      return true;

    const std::string above = util::getDirName(path);

    if (above == path)
      return false;

    path = above;
  }
}

} // unnamed namespace
#endif

std::string getOutputDirectory(const std::string &output) {
  return util::getDirName(platform::normalizePath(output));
}

OutputCheck checkOutputPath(const std::string &output) {
  platform::FileInfo info;

  if (!platform::getFileInfo(getOutputDirectory(output), true, info) ||
      info.type != platform::FILE_DIRECTORY)
    return OUTPUT_WITHOUT_DIRECTORY;

  if (!platform::getFileInfo(output, false, info))
    return OUTPUT_USABLE;

  if (info.type == platform::FILE_DIRECTORY)
    return OUTPUT_IS_DIRECTORY;

  return info.type == platform::FILE_SYMLINK ? OUTPUT_IS_SYMLINK
                                             : OUTPUT_USABLE;
}

FolderCheck checkPackedFolder(const std::string &folder,
                              const std::string &output) {
#ifdef _WIN32
  static_cast<void>(folder);
  static_cast<void>(output);
  return FOLDER_UNSUPPORTED;
#else
  platform::FileInfo info;

  if (!platform::getFileInfo(folder, true, info))
    return FOLDER_MISSING;

  if (info.type != platform::FILE_DIRECTORY)
    return FOLDER_NOT_DIRECTORY;

  return isInside(getOutputDirectory(output), info) ? FOLDER_HOLDS_OUTPUT
                                                    : FOLDER_USABLE;
#endif
}

} // namespace package
