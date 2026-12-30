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
 *  exception for OpenSSL; see hdiutil/COPYING.                       *
 ***********************************************************************/

#include "create/create.h"

#include "output/report.h"

namespace create {

bool run(const Options &options, std::ostream &out, std::string &error) {
#ifdef _WIN32
  error = "creating disk images is not supported on Windows";
  return false;
#else
  diskimage::CreateRequest request;
  request.sources = options.sources;
  request.image = options.image;
  request.overwrite = options.overwrite;
  request.hasVolumeName = options.hasVolumeName;
  request.volumeName =
      options.volumeName.empty() ? "untitled" : options.volumeName;
  request.fileSystem = options.fileSystem;
  request.layout = options.layout;
  request.sectors = options.sectors;
  request.hasUid = options.hasUid;
  request.hasGid = options.hasGid;
  request.hasMode = options.hasMode;
  request.uid = options.uid;
  request.gid = options.gid;
  request.mode = options.mode;
  request.format.raw = options.raw;
  request.format.compression = options.compression;
  request.format.level = options.level;
  output::Progress progress(out);

  if (options.puppetStrings)
    request.progress = progress.callback();

  if (!diskimage::create(request, error))
    return false;

  if (!options.quiet)
    output::printCreated(out, options.image, options.plist);

  return true;
#endif
}

} // namespace create
