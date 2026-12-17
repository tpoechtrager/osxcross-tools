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

#include <string>
#include <vector>

#include "bundle/resources.h"

namespace bundle {

// One set of changes for the whole tree, including nested code. No files
// are written until the outer signature has been computed.
class Changes {
public:
  explicit Changes(bool dryRun = false) : dryRun(dryRun) {}

  void write(const std::string &path, util::Bytes data);
  void remove(const std::string &path);
  bool apply(std::string &error);

  std::vector<Attribute> attributes;

private:
  struct File {
    std::string path;
    util::Bytes data;
    bool erase;
    std::string temporary;
    bool saved;
    bool installed;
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
