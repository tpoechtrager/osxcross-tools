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

#ifndef XC_SDK_GEN_EXTRACT_PENDING_FILES_H
#define XC_SDK_GEN_EXTRACT_PENDING_FILES_H

// The output files of a run. Each is written under a temporary name in the
// output directory (".<name>.part") and gets its final name in publish(),
// which runPlan() calls after every check that covers the bytes of the files
// has passed. A run that fails before leaves no file under a final name and
// deletes the temporary files; a run that is killed leaves the temporary
// files and no file under a final name.

#include <functional>
#include <string>
#include <utility>
#include <vector>

#include "extract/report.h"

namespace extract {

class PendingFiles {
public:
  // Without 'force', publish() never replaces an existing path.
  PendingFiles(const std::string &outputDir, bool force);

  // Deletes the temporary files that did not get their final names.
  ~PendingFiles();

  PendingFiles(const PendingFiles &) = delete;
  PendingFiles &operator=(const PendingFiles &) = delete;

  // Creates the temporary file of the output 'fileName' with 'make', which
  // must create a new file at the path that it gets and fail with errno
  // EEXIST if the path is taken; then other names are tried, so that an
  // existing file or link is never truncated or followed. 'partial' is the
  // path of the file. 'make' sets 'error' for other failures.
  bool create(const std::string &fileName,
              const std::function<bool(const std::string &)> &make,
              std::string &partial, std::string &error);

  // Like create(), for a temporary file whose final name is not known yet;
  // the file is not added to the set (see add()).
  static bool
  createPartial(const std::string &outputDir, const std::string &fileName,
                const std::function<bool(const std::string &)> &make,
                std::string &partial);

  // Takes over 'partial', a complete temporary file in the output directory
  // that is published as 'fileName'.
  void add(const std::string &partial, const std::string &fileName);

  // A line that publish() prints once the files have their names, such as
  // "Wrote ...", in the order of the calls.
  void note(Verbosity level, const std::string &text);

  // Gives every file its final name and prints the notes. Without 'force'
  // the name is taken first by creating an empty file, which fails if
  // anything is there; with it, an existing file or link is replaced in one
  // step. If a rename fails, the files that were published and did not exist
  // before are deleted again; those that replaced others stay.
  bool publish(Reporter *reporter, std::string &error);

  // The final paths of the files, in the order of create() and add().
  std::vector<std::string> paths() const;

private:
  struct File {
    std::string partial; // empty once the file has its final name
    std::string path;
  };

  std::string outputDir;
  bool force;
  std::vector<File> files;
  std::vector<std::pair<Verbosity, std::string> > notes;
};

} // namespace extract

#endif // XC_SDK_GEN_EXTRACT_PENDING_FILES_H
