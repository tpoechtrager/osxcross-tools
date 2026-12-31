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

#include "common/base/platform/platform.h"
#include "common/base/platform/tree.h"
#include "common/base/util/file.h"
#include "output/report.h"

namespace create {

namespace {

#ifndef _WIN32

const char *const UntitledName = "untitled";

std::string getExtension(const std::string &name) {
  const size_t dot = name.rfind('.');

  if (dot == std::string::npos || dot == 0)
    return std::string();

  std::string extension = name.substr(dot + 1);

  for (char &c : extension) {
    if (c >= 'A' && c <= 'Z')
      c = static_cast<char>(c - 'A' + 'a');
  }

  return extension;
}

// Folders that hdiutil puts into the volume as a whole.
bool isBundle(const std::string &name) {
  const std::string extension = getExtension(name);
  return extension == "app" || extension == "bundle" || extension == "kext" ||
         extension == "pkg";
}

// The name of a source as it was given, also for "." and "..".
std::string getSourceName(const std::string &path) {
  const std::string name = util::getBaseName(path);

  if (name.empty() || name == "." || name == ".." || name == "/")
    return util::getBaseName(platform::getRealPath(path));

  return name;
}

// What the sources of -srcfolder put into the volume and how it is named, as
// hdiutil of macOS 27 does:
//
//   - one folder (or a link to one): its contents
//   - one folder with the extension .app, .bundle, .kext or .pkg: the folder
//   - one file: the file (for a link, under the name of its target)
//   - several sources: each of them under its name
//
// A source that cannot be read is left to the collector to report.
void chooseSources(const std::vector<std::string> &paths,
                   diskimage::CreateRequest &request) {
  request.volumeName = UntitledName;

  if (paths.size() != 1) {
    for (const std::string &path : paths)
      request.sources.push_back({path, false, getSourceName(path)});

    return;
  }

  const std::string &path = paths[0];
  std::string name = getSourceName(path);

  if (!name.empty() && name != "/")
    request.volumeName = name;

  platform::FileInfo info;

  if (platform::getFileInfo(path, true, info) &&
      info.type == platform::FILE_DIRECTORY) {
    const bool bundle = isBundle(name);

    if (bundle)
      request.volumeName = name.substr(0, name.rfind('.'));

    request.sources.push_back({path, !bundle, bundle ? name : std::string()});
    return;
  }

  platform::TreeEntry given;

  if (platform::getTreeEntry(path, false, given) &&
      given.type == platform::FILE_SYMLINK)
    name = util::getBaseName(platform::getRealPath(path));

  request.sources.push_back({path, false, name});
}

#endif

} // unnamed namespace

bool run(const Options &options, std::ostream &out,
         std::vector<std::string> &warnings, std::string &error) {
#ifdef _WIN32
  static_cast<void>(options);
  static_cast<void>(out);
  static_cast<void>(warnings);
  error = "creating disk images is not supported on Windows";
  return false;
#else
  diskimage::CreateRequest request;
  chooseSources(options.sources, request);
  request.image = options.image;
  request.overwrite = options.overwrite;

  if (options.hasVolumeName)
    request.volumeName =
        options.volumeName.empty() ? UntitledName : options.volumeName;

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

  std::string leftOut;

  if (!diskimage::create(request, error, &leftOut))
    return false;

  if (!leftOut.empty())
    warnings.push_back(leftOut + ": left out of the volume, as the image "
                                 "replaces it");

  if (!options.quiet)
    output::printCreated(out, options.image, options.plist);

  return true;
#endif
}

} // namespace create
