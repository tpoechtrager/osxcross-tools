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

// Fails if 'path', also through symbolic links, is one of the 'inputs', or if
// that cannot be told.
bool isNoInput(const std::string &path,
               const std::vector<std::pair<uint64_t, uint64_t> > &inputs,
               std::string &error) {
  platform::FileInfo info;

  if (inputs.empty())
    return true;

  if (!platform::getFileInfo(path, true, info)) {
    if (errno == ENOENT)
      return true;

    error = "cannot examine '" + path + "': " + describe(errno);
    return false;
  }

  for (const std::pair<uint64_t, uint64_t> &input : inputs) {
    if (input.first == info.device && input.second == info.file) {
      error = "'" + path + "' is the input";
      return false;
    }
  }

  return true;
}

// Whether 'path' itself is 'file', a regular file or, with 'links', a
// symbolic link, which 'info' then describes.
bool isStill(const std::string &path,
             const std::pair<uint64_t, uint64_t> &file, bool links,
             platform::FileInfo &info, std::string &error) {
  if (platform::getFileInfo(path, false, info) &&
      (info.type == platform::FILE_REGULAR ||
       (links && info.type == platform::FILE_SYMLINK)) &&
      info.device == file.first &&
      info.file == file.second)
    return true;

  error = "'" + path + "' is not the file that is replaced";
  return false;
}

} // unnamed namespace

OutputFile::~OutputFile() { abandon(); }

bool OutputFile::open(
    const std::string &path, bool replace,
    const std::vector<std::pair<uint64_t, uint64_t> > &others,
    std::string &error, const std::pair<uint64_t, uint64_t> *replaced,
    bool keep) {
  abandon();
  committed = false;
  synced = false;
  hasReplaced = replaced != nullptr;
  keepMode = hasReplaced && keep;

  if (replaced)
    replacedFile = *replaced;
  destination = path;
  overwrite = replace;
  inputs = others;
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
  if (!isNoInput(destination, inputs, error) ||
      (hasReplaced && !isStill(destination, replacedFile, !keepMode, info,
                               error)))
    return false;

  // With 'keepMode' the mode of the replaced file is set at the end.
  const unsigned mode = keepMode ? 0600 : 0666;

  const std::string directory = getDirName(destination);

  // A random name in the directory; 100 tries, as names are taken only by
  // other processes.
  for (int attempt = 0; attempt < 100; ++attempt) {
    uint8_t random[8];

    if (!platform::getRandomBytes(random, sizeof(random))) {
      error = "cannot get random numbers";
      return false;
    }

    // Without the name of the destination, which may be as long as a name
    // can be.
    const std::string candidate =
        joinPath(directory, ".tmp-" + toHex(random, sizeof(random)));

    if (writer.create(candidate, mode)) {
      temporary = candidate;

      // The umask must not take away what reading it back needs.
      if (keepMode && !setMode(temporary, mode)) {
        error = "cannot set the mode of a file in '" + directory +
                "': " + describe(errno);
        abandon();
        return false;
      }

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
  synced = false;
  return writer.isOpen() && writer.write(data, size);
}

bool OutputFile::sync(std::string &error) {
  synced = writer.isOpen() && writer.sync();

  if (synced)
    return true;

  error = "cannot write '" + destination + "': " + describe(errno);
  abandon();
  return false;
}

bool OutputFile::commit(std::string &error,
                        const platform::SignalBlock *block) {
  if (temporary.empty()) {
    error = "no output file";
    return false;
  }

  // A file that keeps the mode of another replaces the only other copy of
  // its data, so it has to be on the disk first.
  if (keepMode && !synced && !sync(error))
    return false;

  if (!writer.close()) {
    error = "cannot write '" + destination + "': " + describe(errno);
    abandon();
    return false;
  }

  // Since open(), an input may have been moved there, and a long time may
  // have passed since the last write.
  platform::FileInfo old;

  if (!isNoInput(destination, inputs, error) ||
      (hasReplaced && !isStill(destination, replacedFile, !keepMode, old,
                               error)) ||
      (keepMode && !copyMode(old, error))) {
    abandon();
    return false;
  }

  if (block && block->isPending()) {
    error = "interrupted";
    abandon();
    return false;
  }

  const bool done = overwrite
                        ? platform::renameFileOver(temporary, destination)
                        : platform::renameFileNew(temporary, destination);
  const int number = errno;

  if (!done) {
    error = !overwrite && number == EEXIST
                ? "'" + destination + "' exists"
                : "cannot create '" + destination + "': " + describe(number);
    abandon();
    return false;
  }

  committed = true;
  temporary.clear();
  return true;
}

bool OutputFile::copyMode(const platform::FileInfo &old, std::string &error) {
  platform::FileInfo info;
  unsigned mode = old.mode & 0777;

  if (platform::getFileInfo(temporary, false, info)) {
    // Another group gets what everyone gets.
    if (info.group != old.group)
      mode = (mode & ~070u) | ((mode & 07u) << 3);

    if (setMode(temporary, mode))
      return true;
  }

  error = "cannot set the mode of '" + destination + "': " + describe(errno);
  return false;
}

void OutputFile::abandon() {
  if (committed || temporary.empty())
    return;

  writer.close();
  platform::removeFile(temporary);
  temporary.clear();
}

} // namespace util
