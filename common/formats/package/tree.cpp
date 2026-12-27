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

#include "common/base/platform/platform.h"
#include "common/base/util/text.h"

namespace package {

const char *const DefaultTreeFilter =
    "/(\\.svn|CVS|\\.DS_Store|\\.git|\\.hg)$";

namespace {

class Collector : public platform::TreeVisitor {
public:
  // 'components', if not null, are the paths that are taken.
  Collector(const TreeRules &rules, const std::vector<std::string> *components,
            Tree &tree, std::string &refusal, std::string &error)
      : rules(rules), components(components), tree(tree), refusal(refusal),
        error(error) {}

  bool root(const platform::TreeEntry &info) override {
    Entry entry;
    entry.info = info;
    entry.between = components != nullptr;
    tree.entries.push_back(entry);
    parents.assign(1, 0);
    lostEntries.assign(1, false);

    if (isFiltered(".")) {
      refusal = "a filter leaves out the whole folder";
      return false;
    }

    if (isSecret(info, tree.root))
      return false;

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

    if (components && !isSelected(info, entry.between))
      return SKIP;

    if (isFiltered("./" + info.path)) {
      lostEntries[entry.parent] = true;
      return SKIP;
    }

    if (tree.entries.size() > rules.maxEntries) {
      error = "too many entries";
      return STOP;
    }

    if (isSecret(info, tree.root + "/" + info.path))
      return STOP;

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
  // Whether an entry is in a component or a directory on the way to one.
  bool isSelected(const platform::TreeEntry &info, bool &between) const {
    between = false;

    for (const std::string &component : *components)
      if (info.path == component ||
          util::startsWith(info.path, component + "/"))
        return true;

    if (info.type != platform::FILE_DIRECTORY)
      return false;

    for (const std::string &component : *components)
      if (util::startsWith(component, info.path + "/"))
        between = true;

    return between;
  }

  // Sets the refusal for a file of TreeRules::secrets.
  bool isSecret(const platform::TreeEntry &info, const std::string &path) {
    if (!containsFile(rules.secrets, info.device, info.file))
      return false;

    refusal = "'" + printablePath(path) +
              "' is read to sign the package and cannot be part of it";
    return true;
  }

  bool isFiltered(const std::string &path) const {
    for (const util::Regex &filter : rules.filters)
      if (filter.search(path))
        return true;

    return false;
  }

  const TreeRules &rules;
  const std::vector<std::string> *components;
  Tree &tree;
  std::string &refusal;
  std::string &error;
  std::vector<size_t> parents; // of the entry that comes next, by depth
  std::vector<bool> lostEntries; // by the filters, for each entry
};

// The absolute path of 'component' with the links of its folder resolved, as
// the file system resolves them before a "..". The component itself is not
// followed.
std::string resolveComponent(const std::string &component) {
  std::string path = component;

  while (path.size() > 1 && path.back() == '/')
    path.pop_back();

  const size_t slash = path.rfind('/');
  const std::string name =
      slash == std::string::npos ? path : path.substr(slash + 1);

  if (name == "." || name == "..")
    return platform::getRealPath(path);

  const std::string folder =
      slash == std::string::npos ? "."
                                 : slash == 0 ? "/" : path.substr(0, slash);
  const std::string real = platform::getRealPath(folder);
  return real.empty() ? std::string()
                      : util::endsWith(real, "/") ? real + name
                                                  : real + "/" + name;
}

// The names of an absolute path.
std::vector<std::string> splitPath(const std::string &path) {
  std::vector<std::string> names;
  size_t start = 0;

  while (start <= path.size()) {
    const size_t end = std::min(path.find('/', start), path.size());

    if (end > start)
      names.push_back(path.substr(start, end - start));

    start = end + 1;
  }

  return names;
}

std::string joinPath(const std::vector<std::string> &names) {
  std::string path;

  for (const std::string &name : names)
    path += "/" + name;

  return path.empty() ? "/" : path;
}

bool collect(const std::string &root,
             const std::vector<std::string> *components,
             const TreeRules &rules, Tree &tree, std::string &refusal,
             std::string &error) {
  tree.root = root;
  tree.entries.clear();
  tree.warnings.clear();
  refusal.clear();
  error.clear();
  Collector collector(rules, components, tree, refusal, error);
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
  return collect(root, nullptr, rules, tree, refusal, error);
}

bool locateComponents(const std::vector<std::string> &components,
                      ComponentLocations &locations, std::string &refusal,
                      std::string &error) {
  locations = ComponentLocations();
  refusal.clear();
  error.clear();
  std::vector<std::vector<std::string>> parents;
  std::vector<std::string> names;

  for (const std::string &component : components) {
    std::vector<std::string> path =
        splitPath(component.empty() ? component : resolveComponent(component));
    platform::FileInfo info;

    if (component.empty() || path.empty() ||
        !platform::getFileInfo(joinPath(path), false, info)) {
      refusal = "component path \"" + printablePath(component) +
                "\" does not exist";
      return false;
    }

    if (info.type != platform::FILE_DIRECTORY) {
      refusal = "path \"" + printablePath(component) +
                "\" is not a valid bundle component";
      return false;
    }

    names.push_back(path.back());
    path.pop_back();
    parents.push_back(path);
  }

  std::vector<std::string> common = parents.front();

  for (const std::vector<std::string> &parent : parents) {
    size_t length = 0;

    while (length < common.size() && length < parent.size() &&
           common[length] == parent[length])
      ++length;

    common.resize(length);
  }

  locations.root = platform::getRealPath(joinPath(common));
  const std::string prefix =
      util::endsWith(locations.root, "/") ? locations.root
                                          : locations.root + "/";

  for (size_t i = 0; i < parents.size(); ++i) {
    std::string real = platform::getRealPath(joinPath(parents[i]));

    if (!util::endsWith(real, "/"))
      real += "/";

    real += names[i];

    if (!util::startsWith(real, prefix)) {
      refusal = "component path \"" + printablePath(components[i]) +
                "\" leads out of the folder of the components";
      return false;
    }

    locations.paths.push_back(real.substr(prefix.size()));
  }

  return true;
}

bool collectComponentTree(const ComponentLocations &locations,
                          const TreeRules &rules, Tree &tree,
                          std::string &refusal, std::string &error) {
  return collect(locations.root, &locations.paths, rules, tree, refusal,
                 error);
}

bool openEntry(const Tree &tree, size_t index, platform::FileReader &reader) {
  return platform::openFileBelow(tree.root, tree.entries[index].info.path,
                                 reader);
}

} // namespace package
