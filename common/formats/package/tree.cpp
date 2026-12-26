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

    if (tree.entries.size() > rules.maxEntries) {
      error = "too many entries";
      return STOP;
    }

    if (rules.accept && !rules.accept(tree, entry, refusal))
      return STOP;

    if (info.type == platform::FILE_DIRECTORY)
      parents.push_back(tree.entries.size());

    tree.entries.push_back(entry);
    return CONTINUE;
  }

private:
  const TreeRules &rules;
  Tree &tree;
  std::string &refusal;
  std::string &error;
  std::vector<size_t> parents; // of the entry that comes next, by depth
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
  refusal.clear();
  error.clear();
  Collector collector(rules, tree, refusal, error);
  std::string walkError;

  if (!platform::walkTree(root, collector, walkError)) {
    error = walkError;
    return false;
  }

  return refusal.empty() && error.empty();
}

bool openEntry(const Tree &tree, size_t index, platform::FileReader &reader) {
  return platform::openFileBelow(tree.root, tree.entries[index].info.path,
                                 reader);
}

} // namespace package
