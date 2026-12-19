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
 *  exception for OpenSSL; see xc-unpack/COPYING.                      *
 ***********************************************************************/

#include "handler/extract-session.h"

#include <cerrno>

namespace handler {

namespace {

extract::Limits limitsOf(const Request &request) {
  extract::Limits limits;
  limits.maxBytes = request.maxSize;
  return limits;
}

} // unnamed namespace

ExtractSession::ExtractSession(Context &context)
    : context(context),
      extracted(root, limitsOf(context.request), context.request.selection) {
  extracted.setProgress(context.progress);
}

bool ExtractSession::open() {
  const std::string &path = context.request.directory;
  platform::FileInfo info;

  if (platform::getFileInfo(path, false, info)) {
    if (info.type != platform::FILE_DIRECTORY) {
      context.error = "'" + path + "' is " +
                      (info.type == platform::FILE_SYMLINK
                           ? "a symbolic link"
                           : "not a directory") +
                      "; the target must be a new or empty directory";
      return false;
    }
  } else if (errno == ENOENT) {
    if (!platform::makeDirectory(path, 0777)) {
      context.error = "cannot create '" + path + "': " +
                      platform::getErrorMessage(errno);
      return false;
    }
  } else {
    context.error = "cannot examine '" + path + "': " +
                    platform::getErrorMessage(errno);
    return false;
  }

  bool empty = false;

  if (!root.openRoot(path) || !root.isEmpty(empty)) {
    context.error = "cannot open '" + path + "': " +
                    platform::getErrorMessage(errno);
    return false;
  }

  if (!empty) {
    context.error = "'" + path +
                    "' is not empty; the target must be a new or empty "
                    "directory";
    return false;
  }

  return true;
}

Status ExtractSession::finish() {
  const bool done = extracted.finish(context.error);
  context.summary = extracted.summary();
  context.note = extracted.strippedNote();
  return done ? OK : FAILED;
}

} // namespace handler
