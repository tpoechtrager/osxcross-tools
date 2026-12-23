/***********************************************************************
 *  OSXCross codesign                                                  *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see codesign/COPYING.                       *
 ***********************************************************************/

#ifndef OSXCROSS_CODESIGN_BUNDLE_CHANGES_H
#define OSXCROSS_CODESIGN_BUNDLE_CHANGES_H

#include <functional>
#include <string>
#include <vector>

#include "bundle/resources.h"

namespace bundle {

// One set of changes for the whole tree, including nested code. No files
// are written until the outer signature has been computed. Then all new files
// are written next to the old ones, and each is put in place in one step, so
// that no file is ever missing. After an error, or a signal while the new
// files are written, the old files are put back. Signals wait until then.
class Changes {
public:
  explicit Changes(bool dryRun = false) : dryRun(dryRun) {}

  void write(const std::string &path, util::Bytes data);
  void remove(const std::string &path);
  bool apply(std::string &error);

  // Whether a part of the path is a directory that apply() makes. It stays if
  // the program is killed. 'error' then says what to do with it.
  static bool isTemporary(const std::string &path, std::string &error);

  std::vector<Attribute> attributes;

  // For tests: called with the path before each file is prepared and before it
  // is put in place. False is an error.
  std::function<bool(const std::string &path)> onStep;

private:
  struct File {
    std::string path;
    util::Bytes data;
    bool erase;
    std::string temporary;
    bool saved;     // there is a file to put back
    bool installed; // the new file is in place, or the old one was removed
  };

  bool dryRun;
  std::vector<File> files;
  std::vector<std::string> directories;

  bool prepare(File &file, std::string &error);
  bool install(File &file, std::string &error);
  void finish(bool success, std::string &error);
};

} // namespace bundle

#endif // OSXCROSS_CODESIGN_BUNDLE_CHANGES_H
