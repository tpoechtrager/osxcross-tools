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

#ifndef OSXCROSS_COMMON_FORMATS_ARCHIVE_CPIO_LINKS_H
#define OSXCROSS_COMMON_FORMATS_ARCHIVE_CPIO_LINKS_H

// The hard links of a cpio archive, for a reader that makes a copy of the file
// for every path (a tar writer, or an extractor that has no links).
//
// Which link of a file has the data depends on the archive. odc archives
// from most tools have the data with every link; newc archives (and the
// archives of GNU cpio and bsdtar in that format) have it with the last link
// only, and the earlier ones have size 0; some writers put it with the first
// link. The cpio format does not say which, so the sizes of the links tell:
//
//  - no link has data (all sizes are 0): they are empty files and are
//    nothing special;
//  - several links have data: every link is a file of its own with its data
//    (the odc case), and a wanted link without data in such a group is an
//    error (finish() fails), as it is not known which data it should get. A
//    link without data that is not wanted does not matter;
//  - one link has data: it is the carrier, and the links without data get a
//    copy of its data, whether they come before or after it in the archive.
//
// The user reads the archive twice, or reads the headers first. In the first
// pass it gives every entry to note(), also those that it does not want
// (the data may be with a link outside what it extracts), and calls
// finish(). In the second pass action() says for each entry what to do with
// its data. The data is never held here: the entry with the data is read once,
// and the user writes it to its own path and to the other paths that action()
// names; the entries without data are skipped when they come ("deferred").
//
// For each group, finish() also knows the size of the data and the mode and
// modification time of every wanted link without data, as their own headers
// give them, so that an extractor can set them on the copies. The entries are
// identified by the offset of their header, which is the same in both passes.
// The memory is bounded by the limits of the constructor.

#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "common/formats/archive/cpio.h"

namespace archive {

struct CpioLinkGroup;

// What to do with an entry in the second pass.
struct CpioLinkAction {
  CpioLinkAction()
      : readData(false), writeHere(false), defer(false), others(nullptr),
        group(nullptr) {}

  // The data of the entry is needed: ask the reader for it (READ_DATA).
  bool readData;
  // The data goes to the path of this entry (it is wanted).
  bool writeHere;
  // The entry is wanted and has no data: its path gets a copy of the data of
  // another link, which comes before or after it. Write nothing for it now.
  bool defer;
  // The names of the other entries that get the same data, or null. They are
  // the names that note() saw, and valid until the CpioLinks is destroyed.
  const std::vector<std::string> *others;
  // For the entry with the data: the group, with the size and the metadata
  // of the other links ('others' is its names). Null for other entries.
  const CpioLinkGroup *group;
};

// The links without data of one file with a carrier, as finish() found them.
struct CpioLinkGroup {
  CpioLinkGroup() : carrier(0), size(0) {}

  uint64_t carrier;                // header offset of the entry with the data
  uint64_t size;                   // the bytes of data of the carrier
  std::vector<uint64_t> members;   // header offsets of the wanted links
                                   // without data
  std::vector<std::string> names;  // their names, in the same order
  std::vector<uint32_t> modes;     // their modes as stored (with the type)
  std::vector<uint64_t> mtimes;    // their modification times
};

class CpioLinks {
public:
  // 'maxGroups' is the number of hard-linked files that are tracked, 'maxNames'
  // the number of links without data that are wanted (their names are kept).
  CpioLinks(size_t maxGroups, size_t maxNames);

  CpioLinks(const CpioLinks &) = delete;
  CpioLinks &operator=(const CpioLinks &) = delete;

  // First pass: an entry in the order of the archive. 'wanted' tells if its
  // path is among those that the user writes. Only regular files with more
  // than one link matter; others are ignored. Fails, with a reason, if a limit
  // is exceeded.
  bool note(const CpioEntry &entry, bool wanted, std::string &error);

  // End of the first pass. Fails if a wanted link has no data and the data of
  // the file is with several other links (it is not known which one it
  // should get).
  bool finish(std::string &error);

  // Second pass, after finish(): what to do with the entry. An entry that is
  // not part of a group with wanted links without data is as the user
  // wanted it: readData and writeHere are both 'wanted'.
  CpioLinkAction action(const CpioEntry &entry, bool wanted) const;

  // The groups with wanted links without data, after finish().
  const std::vector<CpioLinkGroup> &groups() const { return found; }

  // After finish(): for a wanted link without data whose data is with another
  // link, true and the size of that data. False for every other entry.
  bool getDeferredSize(const CpioEntry &entry, uint64_t &size) const;

  // The same entries: the header offset of the link that has the data.
  bool getDeferredCarrier(const CpioEntry &entry, uint64_t &carrier) const;

private:
  struct Group {
    Group() : carrier(0), size(0), carriers(0) {}

    uint64_t carrier;
    uint64_t size;
    size_t carriers;
    std::vector<uint64_t> members;
    std::vector<std::string> names;
    std::vector<uint32_t> modes;
    std::vector<uint64_t> mtimes;
  };

  size_t maxGroups;
  size_t maxNames;
  size_t nameCount;
  std::map<std::pair<uint64_t, uint64_t>, Group> pending;
  std::vector<CpioLinkGroup> found;
  std::unordered_map<uint64_t, size_t> carriers;
  std::unordered_map<uint64_t, size_t> deferred; // member offset -> group
};

} // namespace archive

#endif // OSXCROSS_COMMON_FORMATS_ARCHIVE_CPIO_LINKS_H
