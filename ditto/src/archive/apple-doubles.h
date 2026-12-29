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

#ifndef OSXCROSS_DITTO_ARCHIVE_APPLE_DOUBLES_H
#define OSXCROSS_DITTO_ARCHIVE_APPLE_DOUBLES_H

// The AppleDouble files of one archive: which of them belong to an entry of
// the archive, and writing their attributes on what was extracted. All other
// "._" files are ordinary files. The destination is never searched for them.

#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "common/base/platform/directory.h"
#include "common/formats/extract/extractor.h"
#include "program/console.h"

namespace archive {

// In an AppleDouble file, macOS stores com.apple.quarantine as "q/", the
// value and a NUL. These change the attribute between the two forms.
void encodeQuarantine(std::vector<platform::Attribute> &attributes);
void decodeQuarantine(std::vector<platform::Attribute> &attributes);

class AppleDoubles {
public:
  // The largest AppleDouble file, and the most that all of them of one
  // archive may have, as they are kept in memory.
  static const uint64_t MaxSize = 64 * 1024 * 1024;
  static const uint64_t MaxTotalSize = 256 * 1024 * 1024;

  // Whether a name is that of an AppleDouble file.
  static bool isCandidate(const std::string &name);

  // Notes every entry of the archive; a later one of a name replaces an
  // earlier one. 'device' and 'file' tell the names of one file apart, and
  // are 0 without hard links.
  void note(const std::string &name, unpack::Entry::Type type,
            uint64_t device = 0, uint64_t file = 0);
  // The data of a candidate. Fails if it is too large.
  bool keep(const std::string &name, const std::vector<uint8_t> &data,
            std::string &error);

  // Decides which candidates are AppleDouble files of an entry.
  void match();

  // Whether the entry of this name is not to be extracted: it is merged, or
  // a directory below __MACOSX that holds only such files.
  bool isMerged(const std::string &name) const;

  // Sets the attributes, after the files and directories were written and
  // before Extractor::finish(). One that cannot be set is written as the file
  // that the archive has.
  bool apply(platform::Directory &root, unpack::Extractor &extractor,
             program::Console &console, std::string &error);

  // The same for files with several names, after Extractor::finish(): before
  // it, a later name is not there, or is still the file that it replaces,
  // which may have names outside of the destination.
  void applyLinked(platform::Directory &root, program::Console &console);

private:
  struct Node {
    unpack::Entry::Type type;
    std::pair<uint64_t, uint64_t> file;
  };

  struct Double {
    std::string owner;
    std::vector<uint8_t> data;
  };

  // Sets the attributes of one AppleDouble file on its owner; returns 0 or
  // the errno value.
  int set(platform::Directory &root, const Double &item) const;

  std::map<std::string, Node> entries;
  std::map<std::string, std::vector<uint8_t> > candidates;
  std::map<std::string, Double> merged; // by the name of the AppleDouble file
  std::set<std::string> skipped;        // directories below __MACOSX
  uint64_t total = 0;
};

} // namespace archive

#endif // OSXCROSS_DITTO_ARCHIVE_APPLE_DOUBLES_H
