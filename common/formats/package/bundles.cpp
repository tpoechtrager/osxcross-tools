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

#include "common/formats/package/bundles.h"

#include <algorithm>
#include <cstdint>

#include "common/base/plist/plist.h"

namespace package {

namespace {

const uint64_t MaxInfoPlistSize = 16 << 20;
const unsigned MaxLinks = 40;

const size_t NotFound = static_cast<size_t>(-1);

// Finds entries of a tree by their names.
class Lookup {
public:
  explicit Lookup(const Tree &tree)
      : tree(tree), children(tree.entries.size()) {
    // The names of each directory are sorted already.
    for (size_t i = 1; i < tree.entries.size(); ++i)
      children[tree.entries[i].parent].push_back(i);
  }

  // The regular file at 'path' below the directory 'directory', or NotFound.
  // Links are followed as long as they stay in the tree.
  size_t findFile(size_t directory, const std::string &path) const {
    unsigned links = 0;
    const size_t index = find(directory, path, links);

    return index != NotFound &&
                   tree.entries[index].info.type == platform::FILE_REGULAR
               ? index
               : NotFound;
  }

private:
  size_t find(size_t current, const std::string &path, unsigned &links) const {
    size_t start = 0;

    while (start <= path.size()) {
      size_t end = path.find('/', start);

      if (end == std::string::npos)
        end = path.size();

      const std::string name = path.substr(start, end - start);
      start = end + 1;

      // As the file system, which goes on from directories only.
      if (tree.entries[current].info.type != platform::FILE_DIRECTORY)
        return NotFound;

      if (name.empty() || name == ".")
        continue;

      if (name == "..") {
        if (current == 0)
          return NotFound;

        current = tree.entries[current].parent;
        continue;
      }

      const size_t child = findChild(current, name);

      if (child == NotFound)
        return NotFound;

      const platform::TreeEntry &info = tree.entries[child].info;

      if (info.type != platform::FILE_SYMLINK) {
        current = child;
        continue;
      }

      if (++links > MaxLinks || info.link.empty() || info.link[0] == '/')
        return NotFound;

      current = find(current, info.link, links);

      if (current == NotFound)
        return NotFound;
    }

    return current;
  }

  size_t findChild(size_t directory, const std::string &name) const {
    const std::vector<size_t> &list = children[directory];
    const auto found = std::lower_bound(
        list.begin(), list.end(), name,
        [this](size_t index, const std::string &wanted) {
          return tree.entries[index].name < wanted;
        });

    return found != list.end() && tree.entries[*found].name == name ? *found
                                                                    : NotFound;
  }

  const Tree &tree;
  std::vector<std::vector<size_t>> children;
};

bool readFile(const Tree &tree, size_t index, std::string &data,
              std::string &error) {
  const std::string name = printablePath(tree.entries[index].info.path);
  const uint64_t size = tree.entries[index].info.size;

  if (size > MaxInfoPlistSize) {
    error = name + " is too large for a property list";
    return false;
  }

  platform::FileReader reader;
  data.resize(static_cast<size_t>(size));
  size_t count = 0;

  if (!openEntry(tree, index, reader) ||
      (size > 0 && !reader.read(0, &data[0], data.size(), count))) {
    error = "cannot read " + name;
    return false;
  }

  if (count != data.size() || reader.getSize() != size) {
    error = name + " has changed while it was read";
    return false;
  }

  return true;
}

PlistString getText(const plist::Value &value) {
  if (value.type == plist::Value::STRING ||
      value.type == plist::Value::INTEGER || value.type == plist::Value::REAL)
    return PlistString(value.string);

  return PlistString();
}

// Marks the folders between 'directory' and the file below it.
void markLayout(const Tree &tree, size_t directory, size_t file,
                std::vector<bool> &layout) {
  for (size_t i = tree.entries[file].parent; i != directory && i != 0;
       i = tree.entries[i].parent)
    layout[i] = true;
}

// The file that CFBundleExecutable names, or 0.
size_t findExecutable(const Lookup &lookup, size_t directory,
                      const std::string &name) {
  if (name.empty())
    return 0;

  size_t file = lookup.findFile(directory, "Contents/MacOS/" + name);

  if (file == NotFound)
    file = lookup.findFile(directory, name);

  return file == NotFound ? 0 : file;
}

std::string leadingNumber(const std::string &text) {
  uint64_t number = 0;

  for (char c : text) {
    if (c < '0' || c > '9')
      break;

    number = std::min<uint64_t>(number * 10 + static_cast<unsigned>(c - '0'),
                                INT32_MAX);
  }

  return std::to_string(number);
}

} // unnamed namespace

bool findBundles(const Tree &tree, std::vector<Bundle> &bundles,
                 std::string &error) {
  static const char *const InfoPlistPaths[] = {
      "Contents/Info.plist", "Resources/Info.plist", "Info.plist"};

  const Lookup lookup(tree);
  std::vector<bool> layout(tree.entries.size(), false);
  bundles.clear();

  // A directory comes before its entries, so a folder of a layout is marked
  // before it is looked at.
  for (size_t i = 0; i < tree.entries.size(); ++i) {
    const Entry &entry = tree.entries[i];

    if (entry.info.type != platform::FILE_DIRECTORY || layout[i])
      continue;

    size_t plistFile = NotFound;

    for (const char *path : InfoPlistPaths) {
      plistFile = lookup.findFile(i, path);

      if (plistFile != NotFound)
        break;
    }

    if (plistFile == NotFound)
      continue;

    markLayout(tree, i, plistFile, layout);

    if (i == 0)
      continue;

    std::string data;

    if (!readFile(tree, plistFile, data, error))
      return false;

    plist::Value info;

    if (!plist::parse(data, info) || !info["CFBundleIdentifier"].isString() ||
        info["CFBundleIdentifier"].string.empty())
      continue;

    Bundle bundle;
    bundle.entry = i;
    bundle.path = entry.info.path;
    bundle.id = info["CFBundleIdentifier"].string;
    bundle.shortVersion = getText(info["CFBundleShortVersionString"]);
    bundle.version = getText(info["CFBundleVersion"]);
    bundle.title = getText(info["CFBundleDisplayName"]).text;

    if (bundle.title.empty())
      bundle.title = getText(info["CFBundleName"]).text;

    bundle.minimumSystemVersion =
        getText(info["LSMinimumSystemVersion"]).text;
    bundle.executable =
        findExecutable(lookup, i, getText(info["CFBundleExecutable"]).text);
    bundles.push_back(bundle);
  }

  std::sort(bundles.begin(), bundles.end(),
            [](const Bundle &a, const Bundle &b) { return a.path < b.path; });
  return true;
}

std::string packageVersion(const Bundle &bundle) {
  const std::string &text = bundle.shortVersion.text;

  if (text.empty())
    return "0";

  std::string version;
  size_t start = 0;

  for (int i = 0; i < 3; ++i) {
    const size_t end = std::min(text.find('.', start), text.size());

    if (i > 0)
      version += '.';

    version += leadingNumber(text.substr(start, end - start));
    start = std::min(end + 1, text.size());
  }

  return version;
}

} // namespace package
