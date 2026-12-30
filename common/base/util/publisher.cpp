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

#include "common/base/util/publisher.h"

#include <algorithm>
#include <memory>
#include <set>

#include "common/base/platform/platform.h"
#include "common/base/util/file.h"
#include "common/base/util/output-file.h"
#include "common/base/util/text.h"

namespace util {

namespace {

// The path with the links of its directory resolved.
std::string getRealOutput(const std::string &path) {
  return joinPath(platform::getRealPath(getDirName(path)), getBaseName(path));
}

bool isNull(const std::string &path) {
  platform::FileInfo info, null;
  return platform::getFileInfo(path, true, info) &&
         platform::getFileInfo("/dev/null", true, null) &&
         info.device == null.device && info.file == null.file;
}

} // unnamed namespace

Publisher::Publisher(const std::vector<std::string> &folders,
                     const std::vector<std::string> &inputs,
                     const std::string &protectedName)
    : protectedName(protectedName) {
  platform::FileInfo info;
  for (const std::string &folder : folders) {
    protectedFolders.push_back(platform::getRealPath(folder));
    if (platform::getFileInfo(folder, true, info))
      protectedIdentities.push_back(Identity(info.device, info.file));
  }

  for (const std::string &input : inputs)
    if (platform::getFileInfo(input, true, info))
      this->inputs.push_back(Identity(info.device, info.file));
}

bool Publisher::isSafe(const std::string &path) const {
  const std::string real = getRealOutput(path);

  for (const std::string &folder : protectedFolders)
    if (real == folder || startsWith(real, folder + "/"))
      return false;

  // By the files too, as a file system can ignore the case of names.
  platform::FileInfo info;
  for (std::string folder = real;;) {
    if (platform::getFileInfo(folder, true, info) &&
        std::find(protectedIdentities.begin(), protectedIdentities.end(),
                  Identity(info.device, info.file)) !=
            protectedIdentities.end())
      return false;
    const std::string parent = getDirName(folder);
    if (parent == folder)
      break;
    folder = parent;
  }

  return !platform::getFileInfo(path, true, info) ||
         std::find(inputs.begin(), inputs.end(),
                   Identity(info.device, info.file)) == inputs.end();
}

bool Publisher::checkDistinct(const std::vector<std::string> &paths,
                              std::string &error) const {
  std::set<std::string> names;
  for (const std::string &path : paths) {
    if (!isNull(path) && !names.insert(getRealOutput(path)).second) {
      error = "two outputs are the file \"" + escape(path) + "\"";
      return false;
    }
  }

  return true;
}

bool Publisher::check(const std::string &path, std::string &error) const {
  if (isSafe(path))
    return true;
  error = "the output \"" + escape(path) + "\" is an input or inside of " +
          protectedName;
  return false;
}

bool Publisher::publish(const std::vector<File> &files,
                        std::string &error) const {
  std::vector<std::unique_ptr<OutputFile>> outputs;
  std::string reason;

  const auto fail = [&](const std::string &path) {
    error = "cannot write \"" + escape(path) + "\": " + escape(reason);
    return false;
  };

  std::vector<std::string> written;
  for (const File &file : files) {
    if (isNull(file.path))
      continue;
    std::unique_ptr<OutputFile> output(new OutputFile);
    if (!check(file.path, error))
      return false;
    if (!output->open(file.path, true, inputs, reason))
      return fail(file.path);
    if (!output->write(file.data.data(), file.data.size())) {
      reason = "write error";
      return fail(file.path);
    }
    outputs.push_back(std::move(output));
    written.push_back(file.path);
  }

  if (beforeCommit)
    beforeCommit();

  platform::SignalBlock signals;
  std::set<Identity> committed;
  const auto rollBack = [&](size_t count) {
    for (size_t j = 0; j < count; ++j)
      platform::removeFile(written[j]);
  };
  for (size_t i = 0; i < outputs.size(); ++i) {
    // A file system can take two names for one, such as by ignoring case; the
    // second file would replace the first. Hard links and symbolic links are
    // replaced and are no such case.
    platform::FileInfo info;
    if (platform::getFileInfo(written[i], false, info) &&
        committed.count(Identity(info.device, info.file))) {
      rollBack(i);
      error = "the file system takes \"" + escape(written[i]) +
              "\" and another output for one file";
      return false;
    }
    if (!outputs[i]->commit(reason)) {
      rollBack(i);
      return fail(written[i]);
    }
    if (platform::getFileInfo(written[i], false, info))
      committed.insert(Identity(info.device, info.file));
  }

  return true;
}

void Publisher::removeStale(const std::vector<std::string> &paths) const {
  for (const std::string &path : paths) {
    platform::FileInfo info;
    // Never a device or another special file, such as /dev/null.
    if (platform::getFileInfo(path, false, info) &&
        (info.type == platform::FILE_REGULAR ||
         info.type == platform::FILE_SYMLINK) &&
        !isNull(path) && isSafe(path))
      platform::removeFile(path);
  }
}

} // namespace util
