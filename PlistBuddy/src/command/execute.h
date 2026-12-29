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
 *  exception for OpenSSL; see PlistBuddy/COPYING.                     *
 ***********************************************************************/

#ifndef OSXCROSS_PLISTBUDDY_COMMAND_EXECUTE_H
#define OSXCROSS_PLISTBUDDY_COMMAND_EXECUTE_H

// The commands, run on the property list of one file.

#include <iosfwd>
#include <string>

#include "command/parser.h"
#include "command/path.h"
#include "common/base/plist/plist.h"

namespace command {

enum Status {
  DONE,
  FAILED, // a message; the exit status is 1 at the end
  ABORT,  // the command is not understood: -c saves nothing
  QUIT    // Exit; -c goes on
};

class Session {
public:
  // noLinks: fail if the path of the file has a symbolic link.
  Session(const std::string &file, bool xml, bool noLinks, std::ostream &out,
          std::ostream &err)
      : file(file), xml(xml), noLinks(noLinks), out(out), err(err),
        root(plist::makeDict()), modified(false) {}

  // Reads the file, or starts an empty dictionary for a missing one. False
  // after a message.
  bool load();

  Status run(const std::string &line);

  // Whether there is anything to save.
  bool isModified() const { return modified; }

  // Writes the file; false after a message.
  bool save();

private:
  bool readList(const std::string &file, plist::Value &value);

  Status print(const std::string &line, size_t pos);
  Status set(const std::string &line, size_t pos);
  Status add(const std::string &line, size_t pos);
  Status copy(const std::string &line, size_t pos);
  Status remove(const std::string &line, size_t pos);
  Status merge(const std::string &line, size_t pos);
  Status importFile(const std::string &line, size_t pos);
  Status clear(const std::string &line, size_t pos);

  // The path argument of 'command'; false after a message.
  bool readPath(const std::string &line, size_t &pos, const char *command,
                Path &path);

  // The entry at 'path', or null after a message of 'command'.
  plist::Value *getEntry(const Path &path, const char *command);

  Status addEntry(const Path &path, const plist::Value &value,
                  const char *command);

  const std::string file;
  const bool xml;     // -x
  const bool noLinks; // -l
  std::ostream &out;
  std::ostream &err;
  plist::Value root;
  bool modified;
};

} // namespace command

#endif // OSXCROSS_PLISTBUDDY_COMMAND_EXECUTE_H
