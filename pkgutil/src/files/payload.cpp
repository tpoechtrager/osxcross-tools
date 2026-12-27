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
 *  exception for OpenSSL; see pkgutil/COPYING.                        *
 ***********************************************************************/

#include "files/payload.h"

#include "common/base/platform/platform.h"
#include "common/formats/archive/file-source.h"
#include "common/formats/archive/pkg.h"
#include "common/formats/archive/xar.h"

namespace files {

int listPayloadFiles(const std::string &path, std::ostream &out,
                     std::ostream &err) {
  archive::FileSource source;
  archive::XarReader reader;
  std::string error;
  platform::FileInfo info;
  const std::string file = platform::normalizePath(path);

  if (!platform::getFileInfo(file, true, info) ||
      info.type != platform::FILE_REGULAR || !source.open(file, error) ||
      !reader.open(source, error)) {
    err << "Could not open package to list files: " << path << "\n";
    return 1;
  }

  for (const archive::XarFile *payload : archive::findPayloads(reader)) {
    // A payload without data or that is not a cpio archive is an error of the
    // package; the lines before it were written.
    if (!archive::listPayload(
            reader, *payload,
            [&out](const std::string &name) {
              out << name << "\n";
              return true;
            },
            error)) {
      err << "pkgutil: " << error << "\n"
          << "Could not open package to list files: " << path << "\n";
      return 1;
    }
  }

  return 0;
}

} // namespace files
