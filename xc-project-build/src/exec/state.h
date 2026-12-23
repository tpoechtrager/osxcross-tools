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
// hexadecimal.

#include <map>
#include <string>

namespace exec {

struct Record {
  std::string signature;
  std::string inputs;
};

class State {
public:
  // The file of the state for an OBJROOT.
  static std::string getPath(const std::string &objRoot);

  // Reads the file; a file that does not exist gives an empty state. Lines
  // that cannot be read are ignored.
  void load(const std::string &path);
  // Writes the file and the directories above it.
  bool save(const std::string &path) const;

  // False if the step has no record.
  bool find(const std::string &key, Record &record) const;
  void set(const std::string &key, const Record &record);
  void erase(const std::string &key);

private:
  std::map<std::string, Record> records;
};

} // namespace exec

#endif // OSXCROSS_XC_PROJECT_BUILD_EXEC_STATE_H
