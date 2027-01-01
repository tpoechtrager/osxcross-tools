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
 *  exception for OpenSSL; see ibtool/COPYING.                         *
 ***********************************************************************/

#ifndef OSXCROSS_IBTOOL_TESTS_HARNESS_NIB_MODEL_H
#define OSXCROSS_IBTOOL_TESTS_HARNESS_NIB_MODEL_H

// NIB archives as the comparison sees them.

#include <map>
#include <memory>
#include <string>
#include <vector>

#include "common/formats/resources/nib-archive.h"

namespace harness {

// Whether the data starts as a NIB archive does.
bool isNibArchive(const util::Bytes &data);

// An archive with the archives that it embeds: the bytes of the NSData of
// NSNib.NSNibFileData and UINib.archiveData. Data elsewhere is only bytes.
struct Tree {
  resources::NibArchive archive;
  std::map<size_t, std::shared_ptr<Tree>> embedded; // by the NSData object
};

// False for data that is no archive or has no objects, and for archives that
// are embedded more than 8 deep.
bool loadTree(const util::Bytes &data, Tree &tree, std::string &error);

// The archive with the embedded ones written into it.
util::Bytes writeTree(const Tree &tree);

// Takes the archive apart into a graph and encodes it again. True if that
// gives the same, apart from the order of the class and key tables. 'runtime'
// is the macOS version the NIB is for, "" for 11.0 and later.
bool canRebuild(const Tree &tree, const std::string &runtime,
                std::string &error);

// Puts the class and key tables of the embedded archives in one order, which
// the comparison ignores, so that their bytes can be compared as text.
void sortEmbeddedTables(Tree &tree);

// What sortConnections() found.
struct Sorting {
  bool distinct = true;  // false: two connections cannot be told apart
  bool permuted = false; // some list has another order now
  // the outlet collections of a NIB of iOS have another order now
  bool collections = false;
  // false: NSOidsKeys does not have the connections in the order of their list
  bool keysFollow = true;
};

// The tolerances of the order of connections and sets. 'storyboard': all
// kinds of connections of AppKit may be in another order, else only
// NSNibConnector and those of accessibility. In a NIB of UIKit, only the outlet
// collections may be in any order among themselves, and in a XIB also the
// destinations of one, but not among the connections of an embedded NIB.
// NSOidsKeys follows the permutation of a list.
void sortConnections(Tree &tree, bool storyboard, Sorting &sorting,
                     bool embedded = false);

// Whether an NSColorSpace has a color profile, "NSICC".
bool hasColorProfile(const Tree &tree);

// Removes the color profiles that have the form of Apple's: the key and the
// data object that only color spaces refer to. True if there was one.
bool removeColorProfiles(Tree &tree);

// Whether the objects have the numbers that the encoder gives them.
bool isNumbered(const Tree &tree);

// Numbers the objects again, in the order the encoder visits them.
void renumber(Tree &tree);

// Whether the text has the form of a UUID.
bool isUUID(const std::string &text);

// The strings with the UUIDs of controllers. A string that something else
// refers to, or that is no UUID, is none of them.
std::vector<size_t> findUUIDs(const resources::NibArchive &archive);

// The path of keys from the root to an object.
class Paths {
public:
  explicit Paths(const resources::NibArchive &archive);
  // Of a long path only the end.
  std::string get(size_t object) const;

private:
  struct Step {
    size_t from;
    std::string key;
  };
  std::string root;
  std::vector<Step> steps; // to each object
};

} // namespace harness

#endif // OSXCROSS_IBTOOL_TESTS_HARNESS_NIB_MODEL_H
