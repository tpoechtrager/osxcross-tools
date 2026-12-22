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

#include "common/base/util/output-file.h"

#include <cerrno>

#include "common/base/util/bytes.h"
#include "common/base/util/file.h"

namespace util {

namespace {

std::string describe(int number) { return platform::getErrorMessage(number); }

} // unnamed namespace

OutputFile::~OutputFile() { abandon(); }

bool OutputFile::open(
    const std::string &path, bool replace,
    const std::vector<std::pair<uint64_t, uint64_t> > &inputs,
    std::string &error) {
  abandon();
  committed = false;
  destination = path;
  overwrite = replace;
  platform::FileInfo info;

  // The destination itself (a link is not followed for the kind of file).
  if (platform::getFileInfo(destination, false, info)) {
    if (info.type == platform::FILE_DIRECTORY) {
      error = "'" + destination + "' is a directory";
      return false;
    }

    if (!overwrite) {
      error = "'" + destination + "' exists";
      return false;
    }

    if (info.type != platform::FILE_REGULAR &&
        info.type != platform::FILE_SYMLINK) {
      error = "'" + destination + "' is not a regular file";
      return false;
    }
  } else if (errno != ENOENT) {
    error = "cannot examine '" + destination + "': " + describe(errno);
    return false;
  }

  // What it refers to, which the input must not be.
  if (platform::getFileInfo(destination, true, info)) {
    for (const std::pair<uint64_t, uint64_t> &input : inputs) {
      if (input.first == info.device && input.second == info.file) {
        error = "'" + destination + "' is the input";
        return false;
      }
    }
  }

  const std::string directory = getDirName(destination);
  const std::string name = getBaseName(destination);

  // A random name in the directory; 100 tries, as names are taken only by
  // other processes.
  for (int attempt = 0; attempt < 100; ++attempt) {
    uint8_t random[8];

    if (!platform::getRandomBytes(random, sizeof(random))) {
      error = "cannot get random numbers";
      return false;
    }

    const std::string candidate =
        joinPath(directory, "." + name + ".tmp-" +
                                toHex(random, sizeof(random)));

    if (writer.create(candidate, 0666)) {
      temporary = candidate;
      return true;
    }

    if (errno != EEXIST) {
      error = "cannot create a file in '" + directory +
              "': " + describe(errno);
      return false;
    }
  }

  error = "cannot find an unused temporary name in '" + directory + "'";
  return false;
}

bool OutputFile::write(const uint8_t *data, size_t size) {
  return writer.isOpen() && writer.write(data, size);
}

bool OutputFile::commit(std::string &error) {
  if (temporary.empty()) {
    error = "no output file";
    return false;
  }

  if (!writer.close()) {
    error = "cannot write '" + destination + "': " + describe(errno);
    abandon();
    return false;
  }

  platform::FileInfo info;

  if (!overwrite && platform::getFileInfo(destination, false, info)) {
    error = "'" + destination + "' exists";
    abandon();
    return false;
  }

  const bool done = platform::renameFileOver(temporary, destination);
  const int number = errno;

  if (!done) {
    error = "cannot create '" + destination + "': " + describe(number);
    abandon();
    return false;
  }

  committed = true;
  temporary.clear();
  return true;
}

void OutputFile::abandon() {
  if (committed || temporary.empty())
    return;

  writer.close();
  platform::removeFile(temporary);
  temporary.clear();
}

} // namespace util
