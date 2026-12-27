/***********************************************************************
 *  OSXCross xc-project-build                                          *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see xc-project-build/COPYING.               *
 ***********************************************************************/


#ifndef OSXCROSS_XC_PROJECT_BUILD_EXEC_STATE_H
#define OSXCROSS_XC_PROJECT_BUILD_EXEC_STATE_H

// What earlier builds did, so that a build skips the steps that are up to
// date. Xcode keeps such a database in <OBJROOT>/XCBuildData/; this file
// lies next to it:
//
//   <OBJROOT>/XCBuildData/osxcross-build-state.txt
//
// with one line per step that ran successfully:
//
//   <key> <signature> <inputs>
//
// The key names the step, the signature its command, the inputs the
// modification times of the files it read. All three are MD5 digests in
// hexadecimal. During a build, changes are appended to the file, so that it
// is right if the build is interrupted: "<key> - -" removes a record, and
// of several lines for a key the last one counts.
//
// The step that wrote a file last is kept as
//
//   writer <key> <path>
//
// so that a step does not take the file of another one, from a build in
// between, for its own. Nothing is known about files without such a line.
//
// The files that a target put into its bundle, and those of its Swift module
// elsewhere, are kept as
//
//   output <place> <path>
//
// where <place> is a digest that names the target and the bundle or the
// directories. "file" instead of "output" stands for one that is a single
// file: a directory in its place is not from a build. The lines are written
// when a step makes the files. Those that a build only plans to make can be
// there already, from somebody else.

#include <map>
#include <string>
#include <vector>

namespace exec {

struct Record {
  std::string signature;
  std::string inputs;
};

// The paths of outputs, and whether each is a single file. The others can be
// directories, such as a copied framework.
using Outputs = std::map<std::string, bool>;

class State {
public:
  // The file of the state for an OBJROOT.
  static std::string getPath(const std::string &objRoot);

  // Reads the file; a file that does not exist gives an empty state. Lines
  // that cannot be read are ignored.
  void load(const std::string &path);
  // Writes the file and the directories above it; nothing if the file has all
  // that there is. False with errno.
  bool save(const std::string &path);

  // False if the step has no record.
  bool find(const std::string &key, Record &record) const;
  void set(const std::string &key, const Record &record);
  void erase(const std::string &key);

  // Appends the record of a step to the file, or that it has none. If the
  // file cannot be written, it is removed: without a state, all steps run.
  // False with errno if that fails, too, and the file has an old state.
  bool append(const std::string &path, const std::string &key);

  // The key of the step that wrote a file last; empty if it is not known.
  std::string getWriter(const std::string &path) const;
  // Sets the writer of files and appends those that change to the file of the
  // state, as append().
  bool setWriter(const std::string &path, const std::string &key,
                 const std::vector<std::string> &files);

  // The files that a target put into a place.
  const Outputs &getOutputs(const std::string &place);
  void setOutputs(const std::string &place, const Outputs &paths);
  // Adds files to a place and appends those that change to the file of the
  // state, as append().
  bool addOutputs(const std::string &path, const std::string &place,
                  const Outputs &files);
  // Whether another place than the given one has the file.
  bool isOutputOfOther(const std::string &path, const std::string &place) const;

private:
  std::map<std::string, Record> records;
  std::map<std::string, std::string> writers;
  std::map<std::string, Outputs> outputs;
  bool changed = false; // since load() or save()

  bool appendLines(const std::string &path, const std::string &lines);
};

} // namespace exec

#endif // OSXCROSS_XC_PROJECT_BUILD_EXEC_STATE_H
