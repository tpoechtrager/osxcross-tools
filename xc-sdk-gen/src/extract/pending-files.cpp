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
 *  exception for OpenSSL; see xc-sdk-gen/COPYING.                     *
 ***********************************************************************/

#include "extract/pending-files.h"

#include <cerrno>

#include "common/base/platform/platform.h"
#include "common/base/util/file.h"

namespace extract {

namespace {

// How many names are tried for a temporary file.
const unsigned MaxPartialAttempts = 100;

} // unnamed namespace

PendingFiles::PendingFiles(const std::string &outputDir, bool force)
    : outputDir(outputDir), force(force) {}

PendingFiles::~PendingFiles() {
  for (const File &file : files) {
    if (!file.partial.empty())
      platform::removeFile(file.partial);
  }
}

bool PendingFiles::createPartial(
    const std::string &outputDir, const std::string &fileName,
    const std::function<bool(const std::string &)> &make,
    std::string &partial) {
  for (unsigned attempt = 0; attempt < MaxPartialAttempts; attempt++) {
    const std::string suffix =
        attempt == 0 ? std::string() : "." + std::to_string(attempt);
    const std::string candidate =
        util::joinPath(outputDir, "." + fileName + suffix + ".part");
    errno = 0;

    if (make(candidate)) {
      partial = candidate;
      return true;
    }

    if (errno != EEXIST)
      return false;
  }

  return false;
}

bool PendingFiles::create(const std::string &fileName,
                          const std::function<bool(const std::string &)> &make,
                          std::string &partial, std::string &error) {
  if (createPartial(outputDir, fileName, make, partial)) {
    // A name that was taken may have left a message.
    error.clear();
    add(partial, fileName);
    return true;
  }

  if (error.empty())
    error = "cannot create a temporary file for " + fileName + " in " +
            outputDir;

  return false;
}

void PendingFiles::add(const std::string &partial,
                       const std::string &fileName) {
  File file;
  file.partial = partial;
  file.path = util::joinPath(outputDir, fileName);
  files.push_back(file);
}

void PendingFiles::note(Verbosity level, const std::string &text) {
  notes.push_back(std::make_pair(level, text));
}

bool PendingFiles::publish(Reporter *reporter, std::string &error) {
  // The paths that did not exist before, which a failure deletes again.
  std::vector<std::string> created;
  bool ok = true;

  for (File &file : files) {
    bool existed = true;

    if (!force) {
      platform::FileWriter reserve;

      if (!reserve.create(file.path) || !reserve.close()) {
        error = errno == EEXIST ? file.path + " exists (use -f to overwrite it)"
                                : "cannot create " + file.path;
        ok = false;
        break;
      }

      existed = false;
    } else {
      existed = util::pathExists(file.path);
    }

    if (!existed)
      created.push_back(file.path);

    if (!platform::renameFileOver(file.partial, file.path)) {
      error = "cannot create " + file.path;
      ok = false;
      break;
    }

    file.partial.clear();
  }

  if (!ok) {
    // The destructor deletes the temporary files that are left.
    for (const std::string &path : created)
      platform::removeFile(path);

    return false;
  }

  if (reporter != nullptr) {
    for (const std::pair<Verbosity, std::string> &line : notes)
      reporter->line(line.first, line.second);
  }

  return true;
}

std::vector<std::string> PendingFiles::paths() const {
  std::vector<std::string> result;

  for (const File &file : files)
    result.push_back(file.path);

  return result;
}

} // namespace extract
