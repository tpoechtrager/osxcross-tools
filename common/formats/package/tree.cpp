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


#include "common/formats/package/tree.h"

#include <algorithm>

#include "common/base/util/text.h"

namespace package {

const char *const DefaultTreeFilter =
    "/(\\.svn|CVS|\\.DS_Store|\\.git|\\.hg)$";

namespace {

class Collector : public platform::TreeVisitor {
public:
  Collector(const TreeRules &rules, Tree &tree, std::string &refusal,
            std::string &error)
      : rules(rules), tree(tree), refusal(refusal), error(error) {}

  bool root(const platform::TreeEntry &info) override {
    Entry entry;
    entry.info = info;
    tree.entries.push_back(entry);
    parents.assign(1, 0);
    lostEntries.assign(1, false);

    if (isFiltered(".")) {
      refusal = "a filter leaves out the whole folder";
      return false;
    }

    return true;
  }

  Action entry(const platform::TreeEntry &info) override {
    const size_t depth = static_cast<size_t>(
        std::count(info.path.begin(), info.path.end(), '/') + 1);
    parents.resize(depth);

    Entry entry;
    entry.parent = parents.back();
    entry.name = info.path.substr(info.path.rfind('/') + 1);
    entry.info = info;
    ++tree.entries[entry.parent].diskEntries;

    if (isFiltered("./" + info.path)) {
      lostEntries[entry.parent] = true;
      return SKIP;
    }

    if (tree.entries.size() > rules.maxEntries) {
      error = "too many entries";
      return STOP;
    }

    if (rules.accept) {
      std::string reason;
      const Decision decision = rules.accept(tree, entry, reason);

      if (decision == REFUSE) {
        refusal = reason;
        return STOP;
      }

      if (decision == LEAVE_OUT) {
        if (!reason.empty())
          tree.warnings.push_back(reason);

        return SKIP;
      }
    }

    if (info.type == platform::FILE_DIRECTORY)
      parents.push_back(tree.entries.size());

    tree.entries.push_back(entry);
    lostEntries.push_back(false);
    return CONTINUE;
  }

  // Takes out the directories that the filters left empty, also those that
  // are empty because of this.
  void removeEmptied() {
    std::vector<uint32_t> kept(tree.entries.size(), 0);
    std::vector<bool> removed(tree.entries.size(), false);
    bool found = false;

    // Entries follow their directory, so the counts are complete when a
    // directory is reached from the end.
    for (size_t i = tree.entries.size() - 1; i > 0; --i) {
      const size_t parent = tree.entries[i].parent;

      if (lostEntries[i] && kept[i] == 0) {
        removed[i] = found = true;
        lostEntries[parent] = true;
      } else {
        ++kept[parent];
      }
    }

    if (!found)
      return;

    std::vector<size_t> positions(tree.entries.size(), 0);
    size_t count = 0;

    for (size_t i = 0; i < tree.entries.size(); ++i) {
      if (removed[i])
        continue;

      Entry &entry = tree.entries[i];

      if (i > 0)
        entry.parent = positions[entry.parent];

      positions[i] = count;

      if (count != i)
        tree.entries[count] = std::move(entry);

      ++count;
    }

    tree.entries.resize(count);
  }

private:
  bool isFiltered(const std::string &path) const {
    for (const util::Regex &filter : rules.filters)
      if (filter.search(path))
        return true;

    return false;
  }

  const TreeRules &rules;
  Tree &tree;
  std::string &refusal;
  std::string &error;
  std::vector<size_t> parents; // of the entry that comes next, by depth
  std::vector<bool> lostEntries; // by the filters, for each entry
};

} // unnamed namespace

std::string printablePath(const std::string &path) {
  static const char Digits[] = "0123456789abcdef";
  std::string out;

  for (char c : util::escape(path)) {
    const unsigned char byte = static_cast<unsigned char>(c);

    if (byte < 0x80)
      out += c;
    else
      out += std::string("\\x") + Digits[byte >> 4] + Digits[byte & 15];
  }

  return out;
}

bool collectTree(const std::string &root, const TreeRules &rules, Tree &tree,
                 std::string &refusal, std::string &error) {
  tree.root = root;
  tree.entries.clear();
  tree.warnings.clear();
  refusal.clear();
  error.clear();
  Collector collector(rules, tree, refusal, error);
  std::string walkError;

  if (!platform::walkTree(root, collector, walkError)) {
    error = walkError;
    return false;
  }

  if (!refusal.empty() || !error.empty())
    return false;

  collector.removeEmptied();
  return true;
}

bool openEntry(const Tree &tree, size_t index, platform::FileReader &reader) {
  return platform::openFileBelow(tree.root, tree.entries[index].info.path,
                                 reader);
}

} // namespace package
