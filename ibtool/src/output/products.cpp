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

#include "output/products.h"

#include <algorithm>
#include <set>

#include "common/base/plist/plist.h"
#include "common/base/util/file.h"
#include "common/base/util/text.h"
#include "output/names.h"

namespace output {

namespace {

std::vector<std::pair<std::string, util::Bytes>>
sortByName(const std::vector<nib::Nib> &nibs) {
  std::vector<std::pair<std::string, util::Bytes>> sorted;
  for (const nib::Nib &nib : nibs)
    sorted.emplace_back(nib.name, nib.data);
  std::sort(sorted.begin(), sorted.end());
  return sorted;
}

bool isSame(const nib::Result &a, const nib::Result &b) {
  if (plist::writeXML(a.info) != plist::writeXML(b.info))
    return false;
  return sortByName(a.nibs) == sortByName(b.nibs);
}

// The name of the file for a system in the folder of a NIB; 'first' for the
// deployment target.
std::string getVersionedName(const Compiled &compiled, bool first) {
  const target::Version &runtime = compiled.runtime;
  if (compiled.platform == target::IOS)
    return first ? "runtime.nib"
                 : "objects-" + std::to_string(runtime.major) + "." +
                       std::to_string(runtime.minor) + "+.nib";
  // The number of the first file is at least that of macOS 10.13.
  const int number = std::max(
      101300,
      runtime.major * 10000 + runtime.minor * 100 + runtime.patch);
  return "keyedobjects-" + std::to_string(number) + ".nib";
}

} // unnamed namespace

void removeRepeated(std::vector<Compiled> &results) {
  std::vector<Compiled> kept;
  for (Compiled &compiled : results)
    if (kept.empty() || !isSame(kept.back().result, compiled.result))
      kept.push_back(std::move(compiled));
  results.swap(kept);
}

bool checkStoryboard(const std::vector<Compiled> &results,
                     std::string &error) {
  std::set<std::string> first;
  for (const Compiled &compiled : results) {
    std::set<std::string> names, folded;
    for (const nib::Nib &nib : compiled.result.nibs) {
      // Names come from ids of the document, which are ASCII; how a file
      // system folds others is not known.
      std::string lower = nib.name;
      for (char &c : lower) {
        if (static_cast<unsigned char>(c) >= 0x80) {
          error = "the name \"" + util::clean(nib.name) +
                  "\" of a NIB is not supported";
          return false;
        }
        if (c >= 'A' && c <= 'Z')
          c = static_cast<char>(c - 'A' + 'a');
      }
      if (!isFileName(nib.name) || !folded.insert(lower).second) {
        error = "the name \"" + util::clean(nib.name) +
                "\" of a NIB is not supported or used twice";
        return false;
      }
      names.insert(nib.name);
    }
    if (&compiled == &results.front()) {
      first = names;
    } else if (names != first) {
      error = "the NIBs of the systems have different names";
      return false;
    } else if (plist::writeXML(compiled.result.info) !=
               plist::writeXML(results.front().result.info)) {
      // There is one Info.plist for all of them.
      error = "internal error: the systems have different Info.plist files";
      return false;
    }
  }
  return true;
}

bool checkXib(const std::vector<Compiled> &results, std::string &error) {
  for (const Compiled &compiled : results) {
    if (compiled.result.nibs.size() != 1) {
      error = "internal error: a XIB was not compiled into one NIB";
      return false;
    }
  }
  return true;
}

size_t getSize(const std::vector<util::Publisher::File> &files,
               const std::vector<util::Publisher::Folder> &folders) {
  size_t size = 0;
  for (const util::Publisher::File &file : files)
    size += file.data.size();
  for (const util::Publisher::Folder &folder : folders)
    for (const util::Publisher::File &file : folder.files)
      size += file.data.size();
  return size;
}

void addXib(const std::string &path, const std::vector<Compiled> &results,
            std::vector<util::Publisher::File> &files,
            std::vector<util::Publisher::Folder> &folders) {
  if (results.size() == 1) {
    files.push_back(
        util::Publisher::File{path, results[0].result.nibs[0].data});
    return;
  }
  util::Publisher::Folder folder{path, {}};
  for (const Compiled &compiled : results)
    folder.files.push_back(util::Publisher::File{
        getVersionedName(compiled, &compiled == &results.front()),
        compiled.result.nibs[0].data});
  folders.push_back(folder);
}

util::Publisher::Folder
makeStoryboard(const std::string &path, const std::vector<Compiled> &results) {
  util::Publisher::Folder folder{path, {}};
  const std::string info = plist::writeBinary(results[0].result.info);
  folder.files.push_back(
      util::Publisher::File{"Info.plist", util::toBytes(info)});
  for (const Compiled &compiled : results) {
    for (const nib::Nib &nib : compiled.result.nibs) {
      std::string name = nib.name + ".nib";
      if (results.size() > 1)
        name = util::joinPath(
            name, getVersionedName(compiled, &compiled == &results.front()));
      folder.files.push_back(util::Publisher::File{name, nib.data});
    }
  }
  return folder;
}

} // namespace output
