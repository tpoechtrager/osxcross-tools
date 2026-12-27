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
 *  exception for OpenSSL; see actool/COPYING.                         *
 ***********************************************************************/

#include "output/publish.h"

#include <algorithm>
#include <memory>

#include "common/base/platform/platform.h"
#include "common/base/util/file.h"
#include "common/base/util/output-file.h"
#include "common/base/util/text.h"

namespace output {

Publisher::Publisher(const std::vector<std::string> &catalogs,
                     const std::vector<std::string> &inputs) {
  for (const std::string &catalog : catalogs)
    this->catalogs.push_back(platform::getRealPath(catalog));

  for (const std::string &input : inputs) {
    platform::FileInfo info;
    if (platform::getFileInfo(input, true, info))
      this->inputs.push_back(std::make_pair(info.device, info.file));
  }
}

bool Publisher::isSafe(const std::string &path) const {
  const std::string real = util::joinPath(
      platform::getRealPath(util::getDirName(path)), util::getBaseName(path));

  for (const std::string &catalog : catalogs)
    if (real == catalog || util::startsWith(real, catalog + "/"))
      return false;

  platform::FileInfo info;
  return !platform::getFileInfo(path, true, info) ||
         std::find(inputs.begin(), inputs.end(),
                   std::make_pair(info.device, info.file)) == inputs.end();
}

bool Publisher::check(const std::string &path, report::Report &report) const {
  if (isSafe(path))
    return true;
  report.error("The output \"" + util::escape(path) +
               "\" is an input or inside of a catalog.");
  return false;
}

bool Publisher::publish(const std::vector<File> &files,
                        report::Report &report) const {
  std::vector<std::unique_ptr<util::OutputFile>> outputs;
  std::string error;

  const auto fail = [&](const std::string &path) {
    report.error("Cannot write \"" + util::escape(path) + "\": " +
                 util::escape(error) + ".");
    return false;
  };

  for (const File &file : files) {
    std::unique_ptr<util::OutputFile> output(new util::OutputFile);
    if (!check(file.path, report))
      return false;
    if (!output->open(file.path, true, inputs, error))
      return fail(file.path);
    if (!output->write(file.data.data(), file.data.size())) {
      error = "write error";
      return fail(file.path);
    }
    outputs.push_back(std::move(output));
  }

  platform::SignalBlock signals;
  for (size_t i = 0; i < outputs.size(); ++i) {
    if (!outputs[i]->commit(error)) {
      for (size_t j = 0; j < i; ++j)
        platform::removeFile(files[j].path);
      return fail(files[i].path);
    }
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
        isSafe(path))
      platform::removeFile(path);
  }
}

} // namespace output
