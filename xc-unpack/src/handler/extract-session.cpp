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

unpack::Limits limitsOf(const Request &request) {
  unpack::Limits limits;
  limits.maxBytes = request.maxSize;
  limits.maxBytesOption = "--max-size";
  return limits;
}

} // unnamed namespace

ExtractSession::ExtractSession(Context &context)
    : context(context),
      extracted(root, limitsOf(context.request), context.request.selection) {
  extracted.setProgress(context.progress);
  extracted.setReplace(context.request.replace);
  std::vector<unpack::FileKey> input;

  for (const std::pair<uint64_t, uint64_t> &id : context.request.input)
    input.push_back(unpack::FileKey(id.first, id.second));

  extracted.setInput(input);
}

ExtractSession::~ExtractSession() { extracted.abandon(context.error); }

bool ExtractSession::openExisting() {
  const std::string &path = context.request.directory;
  platform::FileInfo info;

  if (!platform::getFileInfo(path, false, info)) {
    if (errno == ENOENT)
      return true;

    context.error = "cannot examine '" + path + "': " +
                    platform::getErrorMessage(errno);
    return false;
  }

  if (info.type != platform::FILE_DIRECTORY) {
    context.error = "'" + path + "' is " +
                    (info.type == platform::FILE_SYMLINK
                         ? "a symbolic link"
                         : "not a directory") +
                    "; the target must be a directory or not exist";
    return false;
  }

  // Without the identity of the input a file of the target could be the
  // input.
  if (!context.request.inputKnown) {
    context.error = "cannot identify the input file, so it cannot be "
                    "protected from replacement; use a new target";
    return false;
  }

  if (!root.openRoot(path)) {
    context.error = "cannot open '" + path + "': " +
                    platform::getErrorMessage(errno);
    return false;
  }

  return extracted.rootReady(context.error);
}

bool ExtractSession::create() {
  const std::string &path = context.request.directory;

  if (root.isOpen())
    return true;

  if (!platform::makeDirectory(path, 0777)) {
    context.error = "cannot create '" + path + "': " +
                    platform::getErrorMessage(errno);
    return false;
  }

  if (!root.openRoot(path)) {
    context.error = "cannot open '" + path + "': " +
                    platform::getErrorMessage(errno);
    return false;
  }

  return extracted.rootReady(context.error);
}

Status ExtractSession::finish() {
  const bool done = extracted.finish(context.error);
  context.summary = extracted.summary();
  context.note = extracted.strippedNote();
  return done ? OK : FAILED;
}

} // namespace handler
