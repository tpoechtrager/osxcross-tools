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
#ifndef OSXCROSS_COMMON_FORMATS_EXTRACT_OUTPUT_H
#define OSXCROSS_COMMON_FORMATS_EXTRACT_OUTPUT_H

// What the extraction creates in one open directory, and the messages about
// it. For the code of this directory only.

#include <string>

#include "common/base/platform/directory.h"
#include "common/base/platform/platform.h"

namespace unpack {

struct Entry;

// The path in quotes, with the bytes escaped that a terminal could act on.
std::string quote(const std::string &path);

// The text of errno.
std::string systemError();

// The message for a name that could not be created with this errno. False.
bool collision(const std::string &path, int errorNumber, std::string &error);

// A regular file that is written into a directory. Until it is complete it
// has a temporary name if it replaces an entry, and the mode 0600.
class OutputFile {
public:
  OutputFile() : exists(false), replacing(false) {}

  // Creates the file 'name', which must not exist, or with 'replace' a
  // temporary one. 'path' is for the messages.
  bool create(platform::Directory &dir, const std::string &name,
              const std::string &path, bool replace, std::string &error);

  // Sets mode and time through the descriptor and closes the file.
  bool close(const Entry &entry, std::string &error);

  // Gives a file that replaces an entry its name.
  bool rename(platform::Directory &dir, const Entry &entry,
              std::string &error);

  // Removes the file if it exists, whatever its name is now. 'error', if
  // given, gets what could not be removed.
  void remove(platform::Directory &dir, std::string *error);

  platform::FileWriter writer;
  bool exists;      // created and not removed; Extractor clears it at the end
  bool replacing;   // still has a temporary name
  std::string name; // the one that it has now

private:
  std::string finalName;
};

// Creates the symbolic link of 'entry' as 'name', under a temporary name first
// if it replaces an entry, and removes it again if something fails. 'path' is
// for the messages.
bool writeSymlink(platform::Directory &dir, const Entry &entry,
                  const std::string &name, const std::string &path,
                  bool replacing, std::string &error);

// The mode and the time of a directory that this run created.
bool setAttributes(platform::Directory &dir, const Entry &entry,
                   const std::string &path, std::string &error);

} // namespace unpack

#endif // OSXCROSS_COMMON_FORMATS_EXTRACT_OUTPUT_H
