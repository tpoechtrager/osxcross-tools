/***********************************************************************
 *  OSXCross xc-project-build                                          *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see xc-project-build/COPYING.               *
 ***********************************************************************/

#include "exec/install-source.h"

#include <vector>

#include "common/base/platform/directory.h"
#include "common/base/platform/platform.h"
#include "common/base/util/file.h"

namespace exec {

namespace {

bool isLeftOut(const std::string &name) {
  return name == ".git" || name == ".hg" || name == ".svn" || name == "CVS" ||
         name == ".DS_Store" || name.compare(0, 2, "._") == 0;
}

// The real path of 'path', of which only a part may exist.
std::string resolve(const std::string &path) {
  platform::FileInfo info;

  if (platform::getFileInfo(path, false, info))
    return util::getRealPath(path);

  const std::string parent = util::getDirName(path);

  if (parent == path)
    return path;

  return util::joinPath(resolve(parent), util::getBaseName(path));
}

bool copyFile(const std::string &from, const std::string &to,
              const platform::FileInfo &info) {
  platform::FileReader reader;
  platform::FileWriter writer;

  if (!reader.open(from) || !writer.create(to, 0600))
    return false;

  std::vector<uint8_t> buffer(1u << 20);

  for (uint64_t done = 0; done < info.size;) {
    size_t count = 0;

    if (!reader.read(done, buffer.data(), buffer.size(), count) || !count ||
        !writer.write(buffer.data(), count))
      return false;

    done += count;
  }

  const int64_t billion = 1000000000;
  int64_t seconds = info.modificationTime / billion;
  int64_t nanoseconds = info.modificationTime % billion;

  if (nanoseconds < 0) {
    --seconds;
    nanoseconds += billion;
  }

  return platform::setFileModificationTime(
             writer, seconds, static_cast<uint32_t>(nanoseconds)) &&
         platform::setFileMode(writer, info.mode, false) && writer.close();
}

bool copyFolder(const std::string &from, const std::string &to,
                std::ostream &err, std::string &error) {
  std::vector<std::string> names;

  if (!util::listDirectory(from, names)) {
    error = "cannot read '" + from + "'";
    return false;
  }

  for (const std::string &name : names) {
    if (isLeftOut(name))
      continue;

    const std::string source = util::joinPath(from, name);
    const std::string target = util::joinPath(to, name);
    platform::FileInfo info, present;

    if (!platform::getFileInfo(source, false, info)) {
      error = "cannot read '" + source + "'";
      return false;
    }

    const bool exists = platform::getFileInfo(target, false, present);
    bool copied = true;

    switch (info.type) {
    case platform::FILE_DIRECTORY:
      // A link to a folder at the destination is followed.
      if (exists && platform::getFileInfo(target, true, present) &&
          present.type == platform::FILE_DIRECTORY) {
        copied = copyFolder(source, target, err, error);
      } else {
        copied = !exists && platform::makeDirectory(target, 0700) &&
                 copyFolder(source, target, err, error) &&
                 util::setMode(target, info.mode);
      }
      break;
    case platform::FILE_SYMLINK: {
      std::string link;
      copied = util::readLink(source, link) && util::makeSymlink(link, target);
      break;
    }
    case platform::FILE_REGULAR:
      copied = (!exists || (present.type != platform::FILE_DIRECTORY &&
                            platform::removeFile(target))) &&
               copyFile(source, target, info);
      break;
    default:
      err << "xcodebuild: warning: '" << source
          << "' is not a file, folder or link and is not copied\n";
    }

    if (!copied) {
      // A deeper folder has named its own reason.
      if (error.empty())
        error = "cannot copy '" + source + "' to '" + target + "'";

      return false;
    }
  }

  return true;
}

} // unnamed namespace

bool installSource(const std::string &project, const std::string &destination,
                   std::ostream &err, std::string &error) {
  const std::string source =
      util::getDirName(platform::getAbsolutePath(project));
  const std::string target = platform::getAbsolutePath(destination);
  const std::string realSource = resolve(source);
  const std::string realTarget = resolve(target);
  error.clear();

  if (realTarget == realSource ||
      realTarget.compare(0, realSource.size() + 1, realSource + "/") == 0) {
    error = "the destination is in the folder of the project";
    return false;
  }

  if (!util::makeDirectories(target)) {
    error = "cannot create '" + target + "'";
    return false;
  }

  return copyFolder(source, target, err, error);
}

} // namespace exec
