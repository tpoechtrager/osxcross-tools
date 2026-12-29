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
 *  exception for OpenSSL; see ditto/COPYING.                         *
 ***********************************************************************/

#include "filter/bom.h"

#include <cerrno>

#include "common/base/platform/platform.h"
#include "common/formats/archive/bom-reader.h"
#include "common/formats/archive/file-source.h"

namespace filter {

bool readBomPaths(const std::string &path, std::set<std::string> &paths,
                  std::string &error) {
  platform::FileInfo info;
  archive::FileSource file;
  std::string reason;

  if (!platform::getFileInfo(path, true, info)) {
    error = "ERROR: Can't access " + path + ": " +
            platform::getErrorMessage(errno);
    return false;
  }

  // Opening a FIFO would wait for its other end.
  if (info.type != platform::FILE_REGULAR) {
    error = "ERROR: Can't open bom " + path + ": not a regular file";
    return false;
  }

  if (!file.open(path, reason)) {
    error = "ERROR: Can't open bom " + path + ": " + reason;
    return false;
  }

  archive::BomReader reader(file);
  paths.clear();

  const auto add = [&paths](const std::string &name,
                            const archive::BomRecord &) {
    const std::string relative =
        name.compare(0, 2, "./") == 0 ? name.substr(2) : name;

    for (size_t slash = relative.find('/'); slash != std::string::npos;
         slash = relative.find('/', slash + 1))
      paths.insert(relative.substr(0, slash));

    paths.insert(relative);
  };

  if (!reader.open(reason) || !reader.walk(add, reason)) {
    error = "ERROR: Can't open bom " + path + ": " + reason;
    return false;
  }

  return true;
}

} // namespace filter
