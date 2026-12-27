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
 *  exception for OpenSSL; see hdiutil/COPYING.                       *
 ***********************************************************************/

#include "source/collector.h"

#include <algorithm>
#include <cerrno>
#include <memory>
#include <unordered_map>

#include "common/base/platform/platform.h"
#include "common/base/platform/tree.h"
#include "common/base/util/file.h"
#include "source/file-source.h"

namespace source {

namespace {

const char *const UntitledName = "untitled";

std::string getExtension(const std::string &name) {
  const size_t dot = name.rfind('.');

  if (dot == std::string::npos || dot == 0)
    return std::string();

  std::string extension = name.substr(dot + 1);

  for (char &c : extension) {
    if (c >= 'A' && c <= 'Z')
      c = static_cast<char>(c - 'A' + 'a');
  }

  return extension;
}

// Folders that hdiutil puts into the volume as a whole.
bool isBundle(const std::string &name) {
  const std::string extension = getExtension(name);
  return extension == "app" || extension == "bundle" || extension == "kext" ||
         extension == "pkg";
}

// The name of a source as it was given, also for "." and "..".
std::string getSourceName(const std::string &path) {
  const std::string name = util::getBaseName(path);

  if (name.empty() || name == "." || name == ".." || name == "/")
    return util::getBaseName(platform::getRealPath(path));

  return name;
}

class Collector : public platform::TreeVisitor {
public:
  Collector(const CollectOptions &options, Collection &collection,
            std::string &error)
      : options(options), entries(collection.entries), error(error),
        folder(0) {}

  bool run() {
    entries.clear();
    image::HfsInputEntry root;
    root.type = image::HFS_FOLDER;
    entries.push_back(root);

    if (options.sources.size() > 1) {
      entries[0].name = UntitledName;

      for (size_t i = 0; i < options.sources.size(); ++i) {
        platform::TreeEntry source;
        const std::string &path = options.sources[i];

        if (!describe(path, source))
          return false;

        if (i == 0)
          setRoot(source);

        if (!addSource(path, getSourceName(path), source))
          return false;
      }

      return true;
    }

    const std::string &path = options.sources[0];
    const std::string name = getSourceName(path);
    platform::TreeEntry source;

    if (!describe(path, source))
      return false;

    setRoot(source);
    entries[0].name = name.empty() || name == "/" ? UntitledName : name;

    if (source.type == platform::FILE_DIRECTORY) {
      if (!isBundle(name))
        return addTree(0, path);

      entries[0].name = name.substr(0, name.rfind('.'));
      return addSource(path, name, source);
    }

    // hdiutil gives the file of a link the name of the target.
    platform::TreeEntry given;
    const bool isLink = platform::getTreeEntry(path, false, given) &&
                        given.type == platform::FILE_SYMLINK;
    return addSource(path,
                     isLink ? util::getBaseName(platform::getRealPath(path))
                            : name,
                     source);
  }

  // The entries of the tree that addTree() walks.
  Action entry(const platform::TreeEntry &source) override {
    const size_t slash = source.path.rfind('/');
    const size_t parent =
        slash == std::string::npos
            ? folder
            : folders[source.path.substr(0, slash)];
    const std::string name = slash == std::string::npos
                                 ? source.path
                                 : source.path.substr(slash + 1);
    const std::string full = *tree + "/" + source.path;

    if (isImage(source)) {
      if (source.linkCount == 1)
        return SKIP;

      return fail(full + ": the image is also a source");
    }

    if (source.type == platform::FILE_OTHER)
      return fail(full + ": not a file, folder or symbolic link");

    const size_t index = addEntry(parent, name, source);

    if (index == 0)
      return STOP;

    if (source.type == platform::FILE_DIRECTORY)
      folders[source.path] = index;
    else if (source.type == platform::FILE_SYMLINK)
      entries[index].target = source.link;
    else
      addData(index, tree, source.path, source);

    return CONTINUE;
  }

private:
  Action fail(const std::string &message) {
    error = message;
    return STOP;
  }

  bool describe(const std::string &path, platform::TreeEntry &source) {
    if (!platform::getTreeEntry(path, true, source)) {
      error = path + ": " + platform::getErrorMessage(errno);
      return false;
    }

    if (source.type != platform::FILE_REGULAR &&
        source.type != platform::FILE_DIRECTORY) {
      error = path + ": not a file or folder";
      return false;
    }

    return true;
  }

  bool isImage(const platform::TreeEntry &source) const {
    return options.hasImage && source.type != platform::FILE_DIRECTORY &&
           source.device == options.imageDevice &&
           source.file == options.imageFile;
  }

  // The mode and the owner of the root: those of the source folder, or of the
  // first of several sources; a file also gets the search permissions.
  void setRoot(const platform::TreeEntry &source) {
    image::HfsInputEntry &root = entries[0];
    root.mode = source.type == platform::FILE_DIRECTORY
                    ? source.mode
                    : source.mode | ((source.mode & 0444) >> 2);
    root.uid = source.uid;
    root.gid = source.gid;
  }

  // The new entry, or 0 with an error if there are too many.
  size_t addEntry(size_t parent, const std::string &name,
                  const platform::TreeEntry &source) {
    if (entries.size() >= image::MaxHfsEntries) {
      error = "too many files for a volume";
      return 0;
    }

    image::HfsInputEntry entry;
    entry.parent = parent;
    entry.name = name;
    entry.type = source.type == platform::FILE_DIRECTORY ? image::HFS_FOLDER
                 : source.type == platform::FILE_SYMLINK ? image::HFS_SYMLINK
                                                         : image::HFS_FILE;
    entry.mode = source.mode;
    entry.uid = source.uid;
    entry.gid = source.gid;
    entry.modificationTime =
        std::min(source.modificationTime, options.latestTime);
    entries.push_back(entry);
    return entries.size() - 1;
  }

  void addData(size_t index, const std::shared_ptr<const std::string> &root,
               const std::string &path, const platform::TreeEntry &source) {
    if (source.size == 0)
      return;

    FileState state;
    state.device = source.device;
    state.file = source.file;
    state.size = source.size;
    state.seconds = source.modificationTime;
    state.nanoseconds = source.nanoseconds;
    entries[index].data = std::make_shared<FileSource>(root, path, state);
  }

  // A source as an entry of the root.
  bool addSource(const std::string &path, const std::string &name,
                 const platform::TreeEntry &source) {
    if (isImage(source)) {
      error = path + ": the image is also a source";
      return false;
    }

    const size_t index = addEntry(0, name, source);

    if (index == 0)
      return false;

    if (source.type == platform::FILE_DIRECTORY)
      return addTree(index, path);

    addData(index, std::make_shared<const std::string>(path), std::string(),
            source);
    return true;
  }

  // The contents of the folder 'path' as the contents of the entry 'index'.
  bool addTree(size_t index, const std::string &path) {
    folder = index;
    folders.clear();
    tree = std::make_shared<const std::string>(path);
    std::string walkError;

    if (!platform::walkTree(path, *this, walkError)) {
      error = walkError;
      return false;
    }

    return error.empty();
  }

  const CollectOptions &options;
  std::vector<image::HfsInputEntry> &entries;
  std::string &error;
  // Of the walk: the entry of the folder, its path and the entries of the
  // folders below it.
  size_t folder;
  std::shared_ptr<const std::string> tree;
  std::unordered_map<std::string, size_t> folders;
};

} // unnamed namespace

bool collect(const CollectOptions &options, Collection &collection,
             std::string &error) {
  error.clear();
  return Collector(options, collection, error).run();
}

} // namespace source
