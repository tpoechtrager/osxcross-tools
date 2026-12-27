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

#ifndef OSXCROSS_ACTOOL_OUTPUT_PUBLISH_H
#define OSXCROSS_ACTOOL_OUTPUT_PUBLISH_H

// Writes the output files of a run, all or none, and removes the old ones of a
// run that failed, so that they are not taken for new ones.

#include <functional>
#include <string>
#include <vector>

#include "common/base/util/bytes.h"
#include "report/report.h"

namespace output {

struct File {
  std::string path; // absolute
  util::Bytes data;
};

class Publisher {
public:
  // Nothing is written into or removed from 'catalogs', and no input is
  // replaced.
  Publisher(const std::vector<std::string> &catalogs,
            const std::vector<std::string> &inputs);

  // Whether two of 'paths' name one file; says which. Names that only the file
  // system takes for one are found by publish(). /dev/null may be given more
  // than once.
  bool checkDistinct(const std::vector<std::string> &paths,
                     report::Report &report) const;

  // Whether 'path' may be written; says why not.
  bool check(const std::string &path, report::Report &report) const;

  // Writes all files or, if one fails, leaves none of them. What goes to
  // /dev/null is not written.
  bool publish(const std::vector<File> &files, report::Report &report) const;

  // Called between writing and renaming the files; for tests.
  void setBeforeCommit(const std::function<void()> &hook) {
    beforeCommit = hook;
  }

  // Removes the regular files and links at 'paths' that may be written.
  void removeStale(const std::vector<std::string> &paths) const;

private:
  typedef std::pair<uint64_t, uint64_t> Identity; // device and file

  bool isSafe(const std::string &path) const;

  std::vector<std::string> catalogs; // with links resolved
  std::vector<Identity> folders;     // of the catalogs
  std::vector<Identity> inputs;
  std::function<void()> beforeCommit;
};

} // namespace output

#endif // OSXCROSS_ACTOOL_OUTPUT_PUBLISH_H
