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
 *  exception for OpenSSL; see stapler/COPYING.                        *
 ***********************************************************************/

#include "item/replace.h"

#include <algorithm>
#include <cerrno>
#include <vector>

#include "common/base/util/file.h"

namespace item {

namespace {

const size_t ChunkSize = 1 << 20;

bool fail(Error &error, const std::string &message) {
  error = Error(STATUS_CANNOT_WRITE, message);
  return false;
}

bool failSystem(Error &error, const std::string &what) {
  return fail(error, what + ": " + platform::getErrorMessage(errno));
}

} // unnamed namespace

bool takeStep(const Trust &trust, const char *step, Error &error) {
  if (trust.onStep && !trust.onStep(step))
    return fail(error, std::string("the step \"") + step + "\" failed");

  return true;
}

bool isSameFile(const platform::FileInfo &first,
                const platform::FileInfo &second) {
  return first.type == second.type && first.size == second.size &&
         first.modificationTime == second.modificationTime &&
         first.mode == second.mode && first.device == second.device &&
         first.file == second.file && first.linkCount == second.linkCount &&
         first.user == second.user && first.group == second.group;
}

bool checkReplaceable(const std::string &path,
                      const platform::FileInfo &opened, Error &error) {
  platform::FileInfo info;

  if (!platform::getFileInfo(path, false, info))
    return failSystem(error, "cannot be read");

  if (info.type != platform::FILE_REGULAR)
    return fail(error, "not a regular file (symbolic links are not replaced)");

  if (info.linkCount != 1)
    return fail(error, "the file has more than one name");

  if (!(info.mode & 0200))
    return fail(error, "the file is read-only");

  if (!isSameFile(info, opened))
    return fail(error, "the file changed while it was read");

  return true;
}

bool makeTemporaryName(const std::string &directory, std::string &path,
                       Error &error) {
  uint8_t random[8];

  if (!platform::getRandomBytes(random, sizeof(random)))
    return failSystem(error, "no random numbers");

  path = util::joinPath(directory,
                        ".stapler-" + util::toHex(random, sizeof(random)));
  return true;
}

bool replaceFile(const std::string &path, const platform::FileInfo &info,
                 const ReadOld &read, uint64_t keep, const util::Bytes &suffix,
                 const std::function<bool(const std::string &temporary,
                                          Error &error)> &check,
                 const std::function<void()> &release, const Trust &trust,
                 Error &error) {
  std::string temporary;

  if (!makeTemporaryName(util::getDirName(path), temporary, error) ||
      !takeStep(trust, "create", error))
    return false;

  // Signals wait until the temporary file is renamed or removed.
  platform::SignalBlock block;
  bool stopped = false;
  const auto content = [&](platform::FileWriter &writer) {
    std::vector<uint8_t> buffer(ChunkSize);

    for (uint64_t offset = 0; offset < keep;) {
      const size_t size = static_cast<size_t>(
          std::min<uint64_t>(ChunkSize, keep - offset));
      Error step;

      if (block.isPending() || !takeStep(trust, "write", step)) {
        stopped = true;
        errno = EINTR;
        return false;
      }

      if (!read(offset, buffer.data(), size)) {
        errno = EIO;
        return false;
      }

      if (!writer.write(buffer.data(), size))
        return false;

      offset += size;
    }

    return writer.write(suffix.data(), suffix.size());
  };

  if (!platform::createReplacement(path, temporary, content))
    return stopped ? fail(error, "writing was stopped")
                   : failSystem(error, "cannot write a new file");

  platform::FileInfo written;
  platform::FileInfo now;
  bool ok = false;

  if (!platform::getFileInfo(temporary, false, written))
    failSystem(error, "the new file cannot be read");
  else if (written.user != info.user || written.group != info.group ||
           written.mode != info.mode)
    fail(error, "the owner or mode of the file cannot be kept");
  else if (takeStep(trust, "check", error) && check(temporary, error)) {
    if (!platform::getFileInfo(path, false, now) || !isSameFile(now, info))
      fail(error, "the file changed while it was read");
    else if (block.isPending())
      fail(error, "writing was stopped");
    else if (takeStep(trust, "rename", error)) {
      release();
      ok = platform::renameFileOver(temporary, path);

      if (!ok)
        failSystem(error, "cannot replace the file");
    }
  }

  if (!ok)
    platform::removeFile(temporary);

  return ok;
}

} // namespace item
