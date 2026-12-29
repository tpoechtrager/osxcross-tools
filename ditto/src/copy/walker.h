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
 *  exception for OpenSSL; see ditto/COPYING.                         *
 ***********************************************************************/

#ifndef OSXCROSS_DITTO_COPY_WALKER_H
#define OSXCROSS_DITTO_COPY_WALKER_H

// Reads one source, a tree or a single file, and hands what it keeps to an
// Output: a directory or an archive. The tree is read through open
// directories, so that no link inside of it is followed.

#include <set>
#include <string>
#include <utility>
#include <vector>

#include "common/base/platform/directory.h"
#include "common/base/platform/tree.h"
#include "common/formats/archive/source.h"
#include "copy/policy.h"
#include "program/console.h"
#include "program/options.h"

namespace copy {

struct Item {
  platform::TreeEntry info; // of the source
  std::string name;         // the name to write
  std::string relative;     // below the root of the source; empty for it
  std::string display;      // of the source, for messages
};

typedef std::vector<platform::Attribute> Attributes;

class Output {
public:
  enum Outcome { FAILED, COPIED, HARDLINKED };

  virtual ~Output() {}

  // Also the root of a source that is a directory. False leaves the
  // directory and what is in it out.
  virtual bool enterDirectory(const Item &item,
                              const Attributes &attributes) = 0;
  // After what is in a directory that was entered.
  virtual void leaveDirectory(const Item &item) = 0;
  // 'data' is read at most once, from its start to its end.
  virtual Outcome file(const Item &item, const archive::Source &data,
                       const Attributes &attributes) = 0;
  virtual bool symlink(const Item &item) = 0;
  // A directory that cannot be read, in place of enterDirectory().
  virtual void unreadableDirectory(const Item &) {}
  // Whether a file that grows while it is read is taken as it then is.
  virtual bool follows() const { return false; }
};

class Walker {
public:
  Walker(const program::Options &options, Filter filter,
         program::Console &console, Output &output)
      : options(options), filter(filter), console(console), output(output),
        rootDevice(0) {}

  // 'root' is the resolved path of a directory, 'source' the argument.
  void walkTree(const std::string &root, const std::string &source);

  // A source that is not a directory, at the resolved path 'path', written
  // under 'name'.
  void walkFile(const std::string &path, const std::string &source,
                const std::string &name);

  // Leaves out the file with this device and file number.
  void exclude(uint64_t device, uint64_t file) {
    excluded.insert(std::make_pair(device, file));
  }

  // Whether walking walkTree()'s root reaches 'relative', which is below it.
  // False for a single file.
  bool isArchived(const std::string &relative) const;

  // The line of -v and -V for a source.
  void announceSource(const std::string &source);

private:
  class Visitor;

  void visitFile(platform::Directory &directory, const std::string &name,
                 const Item &item);
  void visitSpecial(const Item &item);
  // Whether --bom lets this path through.
  bool isListed(const std::string &relative) const;

  const program::Options &options;
  Filter filter;
  program::Console &console;
  Output &output;
  uint64_t rootDevice;
  std::string rootPath; // empty for a single file
  std::set<std::pair<uint64_t, uint64_t> > excluded;
};

} // namespace copy

#endif // OSXCROSS_DITTO_COPY_WALKER_H
