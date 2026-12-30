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

#ifndef OSXCROSS_COMMON_BASE_UTIL_PUBLISHER_H
#define OSXCROSS_COMMON_BASE_UTIL_PUBLISHER_H

// Writes the output files of a run, all or none, and removes the old ones of a
// run that failed, so that they are not taken for new ones.

#include <cstdint>
#include <functional>
#include <string>
#include <utility>
#include <vector>

#include "common/base/util/bytes.h"

namespace util {

class Publisher {
public:
  struct File {
    std::string path; // absolute
    Bytes data;
  };

  // Nothing is written into or removed from 'protectedFolders', and no input
  // is replaced. 'protectedName' names one of these folders in messages, as
  // in "a catalog".
  Publisher(const std::vector<std::string> &protectedFolders,
            const std::vector<std::string> &inputs,
            const std::string &protectedName);

  // Whether two of 'paths' name one file; says which. Names that only the file
  // system takes for one are found by publish(). /dev/null may be given more
  // than once.
  bool checkDistinct(const std::vector<std::string> &paths,
                     std::string &error) const;

  // Whether 'path' may be written; says why not.
  bool check(const std::string &path, std::string &error) const;

  // Writes all files or, if one fails, leaves none of them. What goes to
  // /dev/null is not written.
  bool publish(const std::vector<File> &files, std::string &error) const;

  // Called between writing and renaming the files; for tests.
  void setBeforeCommit(const std::function<void()> &hook) {
    beforeCommit = hook;
  }

  // Removes the regular files and links at 'paths' that may be written.
  void removeStale(const std::vector<std::string> &paths) const;

private:
  typedef std::pair<uint64_t, uint64_t> Identity; // device and file

  bool isSafe(const std::string &path) const;

  std::vector<std::string> protectedFolders; // with links resolved
  std::vector<Identity> protectedIdentities;
  std::vector<Identity> inputs;
  std::string protectedName;
  std::function<void()> beforeCommit;
};

} // namespace util

#endif // OSXCROSS_COMMON_BASE_UTIL_PUBLISHER_H
