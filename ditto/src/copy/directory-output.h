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

#ifndef OSXCROSS_DITTO_COPY_DIRECTORY_OUTPUT_H
#define OSXCROSS_DITTO_COPY_DIRECTORY_OUTPUT_H

// Writes what a Walker reads into a directory. Every step goes through
// platform::Directory, a name at a time, without following a link. A file is
// written under a temporary name and renamed when it is complete, so that a
// failure leaves what was there before.

#include <map>
#include <memory>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "common/base/platform/directory.h"
#include "copy/walker.h"

namespace copy {

// The device and the file number.
typedef std::pair<uint64_t, uint64_t> Identity;

class DirectoryOutput : public Output {
public:
  // 'base' is the destination directory and 'display' its name for messages.
  // 'created' tells that this run made it, so that it gets the metadata of
  // the source. A file or directory in 'sources' is never replaced or
  // entered.
  DirectoryOutput(program::Console &console, platform::Directory &base,
                  const std::string &display, bool created,
                  const std::set<Identity> &sources)
      : console(console), base(base), display(display), created(created),
        sources(sources) {}

  bool enterDirectory(const Item &item, const Attributes &attributes) override;
  void leaveDirectory(const Item &item) override;
  Outcome file(const Item &item, const archive::Source &data,
               const Attributes &attributes) override;
  bool symlink(const Item &item) override;
  // Creates it empty and private, as Apple's tool does.
  void unreadableDirectory(const Item &item) override;
  bool follows() const override { return true; }

private:
  struct Level {
    platform::Directory directory;
    bool created;
    Attributes attributes;
  };

  platform::Directory &current();
  std::string show(const Item &item) const;
  // Sets the attributes of an open file or directory. False if one of them
  // failed and the entry is not to be kept.
  bool setAttributes(intptr_t handle, const Attributes &attributes,
                     const std::string &path);
  // Looks at what has the name of the item. False, with a message, if it must
  // not be replaced by a file.
  bool checkReplaced(const Item &item, platform::FileInfo &info, bool &exists);
  bool makeLink(const Item &item, const std::string &first);
  bool writeFile(const Item &item, const archive::Source &data,
                 const Attributes &attributes);
  // Renames the temporary 'name' over the name of the item.
  bool place(const Item &item, const std::string &name);

  program::Console &console;
  platform::Directory &base;
  const std::string display;
  const bool created;
  const std::set<Identity> &sources;
  std::vector<std::unique_ptr<Level> > levels;
  // Of the root of a source.
  Attributes rootAttributes;
  // The destination (below base) of the first name of each source file that
  // has several.
  std::map<Identity, std::string> linked;
};

} // namespace copy

#endif // OSXCROSS_DITTO_COPY_DIRECTORY_OUTPUT_H
