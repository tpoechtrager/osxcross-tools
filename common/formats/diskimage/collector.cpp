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
 *  exception for OpenSSL; see common/COPYING.                        *
 ***********************************************************************/

#include "common/formats/diskimage/collector.h"

#include <algorithm>
#include <cerrno>
#include <memory>
#include <map>
#include <unordered_map>

#include "common/base/platform/attributes.h"
#include "common/base/platform/platform.h"
#include "common/base/platform/tree.h"
#include "common/formats/diskimage/attribute-source.h"
#include "common/formats/diskimage/collected-file.h"

namespace diskimage {

namespace {

const char *const FinderInfoName = "com.apple.FinderInfo";
const char *const ResourceForkName = "com.apple.ResourceFork";
const size_t FinderInfoSize = 32;

class Collector : public platform::TreeVisitor {
public:
  Collector(const CollectOptions &options, Collection &collection,
            std::string &error)
      : options(options), entries(collection.entries),
        emptyFiles(collection.emptyFiles), leftOut(collection.leftOut),
        error(error),
        folder(0), metadata(0), cache(std::make_shared<AttributeCache>()) {}

  bool run() {
    entries.clear();
    leftOut.clear();
    emptyFiles.clear();
    image::VolumeInputEntry root;
    root.type = image::VOLUME_FOLDER;
    root.name = options.volumeName;
    entries.push_back(root);

    if (options.sources.empty()) {
      entries[0].mode = 0755;
      entries[0].uid = platform::getUserId();
      entries[0].gid = platform::getGroupId();
      return true;
    }

    for (size_t i = 0; i < options.sources.size(); ++i) {
      const SourceEntry &given = options.sources[i];
      platform::TreeEntry source;

      if (!describe(given.path, source))
        return false;

      if (i == 0)
        setRoot(source);

      if (!given.contents) {
        if (!addSource(given.path, given.name, source))
          return false;
      } else if (!addRootAttributes(platform::getRealPath(given.path)) ||
                 !addTree(0, given.path)) {
        return false;
      }
    }

    return true;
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

    const std::vector<std::string> &excluded = options.rules.excluded;

    if (parent == 0 &&
        std::find(excluded.begin(), excluded.end(), name) != excluded.end())
      return SKIP;

    if (isImage(source)) {
      if (source.linkCount == 1 && !options.rules.refuseImage) {
        leftOut = full;
        return SKIP;
      }

      return fail(full + ": the image is also a source");
    }

    if (source.type == platform::FILE_OTHER) {
      if (options.rules.skipSpecialFiles)
        return CONTINUE;

      return fail(full + ": not a file, folder or symbolic link");
    }

    const size_t index = addEntry(parent, name, source);

    if (index == 0)
      return STOP;

    if (source.type == platform::FILE_DIRECTORY)
      folders[source.path] = index;
    else if (source.type == platform::FILE_SYMLINK)
      entries[index].target = source.link;
    else if (addLink(index, source))
      return CONTINUE;
    else
      addData(index, tree, source.path, source);

    return addAttributes(index, full) ? CONTINUE : STOP;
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

  // The mode and the owner of the root: those of the first source; a file also
  // gets the search permissions.
  void setRoot(const platform::TreeEntry &source) {
    image::VolumeInputEntry &root = entries[0];
    root.mode = source.type == platform::FILE_DIRECTORY
                    ? source.mode
                    : source.mode | ((source.mode & 0444) >> 2);
    root.uid = source.uid;
    root.gid = source.gid;

    if (options.rules.rootAttributes)
      setTime(root, source);
  }

  // A later time is lowered as a whole, with its nanoseconds.
  void setTime(image::VolumeInputEntry &entry,
               const platform::TreeEntry &source) const {
    const bool late = source.modificationTime >= options.latestTime;
    entry.modificationTime =
        late ? options.latestTime : source.modificationTime;
    entry.modificationNanoseconds = late ? 0 : source.nanoseconds;
  }

  // Whether the entry is another name of a file that is in the volume
  // already. Hard linked symbolic links are written as separate links, as
  // hdiutil does.
  bool addLink(size_t index, const platform::TreeEntry &source) {
    if (source.linkCount < 2 || !options.rules.hardLinks)
      return false;

    const auto inserted = links.insert(
        std::make_pair(std::make_pair(source.device, source.file), index));

    if (inserted.second)
      return false;

    entries[index].hardLinkOf = inserted.first->second;
    return true;
  }

  // The attributes of a folder whose contents are the root of the volume.
  // Even where they are left out, a resource fork is not lost silently.
  bool addRootAttributes(const std::string &path) {
    if (options.rules.rootAttributes)
      return addAttributes(0, path);

    std::vector<std::string> names;

    if (!platform::listAttributes(path, names))
      return errno == ENOTSUP || failAttribute(path);

    for (const std::string &name : names) {
      // It is refused or, if empty, not stored.
      if (name == ResourceForkName && !addAttribute(entries[0], path, name))
        return false;
    }

    return true;
  }

  // The extended attributes of 'path' as those of the entry.
  bool addAttributes(size_t index, const std::string &path) {
    std::vector<std::string> names;

    if (!platform::listAttributes(path, names))
      return errno == ENOTSUP || failAttribute(path);

    for (const std::string &name : names) {
      if (!addAttribute(entries[index], path, name))
        return false;
    }

    return true;
  }

  // Counts what the collection keeps, so that the memory is bounded before
  // the writer counts its records.
  bool keep(uint64_t bytes) {
    metadata += bytes;
    return image::checkMetadataLimit(metadata, options.metadataLimit, error);
  }

  bool failAttribute(const std::string &path) {
    error = path + ": " + platform::getErrorMessage(errno);
    return false;
  }

  bool addAttribute(image::VolumeInputEntry &entry, const std::string &path,
                    const std::string &name) {
    std::vector<uint8_t> value;

    // Each value is read as a whole, so it has to fit into what is left of the
    // limit before there is memory for it.
    if (!platform::readEntryAttribute(path, name, value,
                                      options.metadataLimit - metadata)) {
      if (errno != EFBIG)
        return failAttribute(path + ": " + name);

      image::checkMetadataLimit(UINT64_MAX, options.metadataLimit, error);
      error = path + ": " + name + ": " + error;
      return false;
    }

    const bool embedded = value.size() <= options.maxEmbeddedAttribute;

    if (!keep(name.size() + (embedded ? value.size() : 0))) {
      error = path + ": " + name + ": " + error;
      return false;
    }

    // The writer sets the type and creator of a link in it.
    if (name == FinderInfoName) {
      if (value.size() != FinderInfoSize) {
        error = path + ": " + name + " does not have 32 bytes";
        return false;
      }

      entry.finderInfo = value;
      return true;
    }

    std::shared_ptr<const archive::Source> source;

    if (embedded)
      source = std::make_shared<archive::BufferSource>(value);
    else
      source = std::make_shared<AttributeSource>(cache, path, name, value);

    if (name == ResourceForkName) {
      if (value.empty())
        return true;

      // Only files have a resource fork.
      if (entry.type != image::VOLUME_FILE) {
        error = path + ": the resource fork of a folder or link cannot be "
                       "stored";
        return false;
      }

      entry.resourceFork = source;
      return true;
    }

    const image::VolumeInputAttribute attribute = {name, source};
    entry.attributes.push_back(attribute);
    return true;
  }

  // The new entry, or 0 with an error if there are too many.
  size_t addEntry(size_t parent, const std::string &name,
                  const platform::TreeEntry &source) {
    if (entries.size() >= image::MaxHfsEntries) {
      error = "too many files for a volume";
      return 0;
    }

    if (!keep(name.size() + source.link.size()))
      return 0;

    image::VolumeInputEntry entry;
    entry.parent = parent;
    entry.name = name;
    entry.type = source.type == platform::FILE_DIRECTORY ? image::VOLUME_FOLDER
                 : source.type == platform::FILE_SYMLINK ? image::VOLUME_SYMLINK
                                                         : image::VOLUME_FILE;
    entry.mode = source.mode;
    entry.uid = source.uid;
    entry.gid = source.gid;
    setTime(entry, source);
    entries.push_back(entry);
    return entries.size() - 1;
  }

  void addData(size_t index, const std::shared_ptr<const std::string> &root,
               const std::string &path, const platform::TreeEntry &source) {
    FileState state;
    state.device = source.device;
    state.file = source.file;
    state.size = source.size;
    state.seconds = source.modificationTime;
    state.nanoseconds = source.nanoseconds;
    const std::shared_ptr<const CollectedFile> file =
        std::make_shared<CollectedFile>(root, path, state);

    if (source.size == 0)
      emptyFiles.push_back(file);
    else
      entries[index].data = file;
  }

  // A source as an entry of the root.
  bool addSource(const std::string &path, const std::string &name,
                 const platform::TreeEntry &source) {
    if (isImage(source)) {
      error = path + ": the image is also a source";
      return false;
    }

    const size_t index = addEntry(0, name, source);

    // The attributes are those of what a link points to.
    if (index == 0 || !addAttributes(index, platform::getRealPath(path)))
      return false;

    if (source.type == platform::FILE_DIRECTORY)
      return addTree(index, path);

    if (!addLink(index, source))
      addData(index, std::make_shared<const std::string>(path),
              std::string(), source);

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
  std::vector<image::VolumeInputEntry> &entries;
  std::vector<std::shared_ptr<const CollectedFile> > &emptyFiles;
  std::string &leftOut;
  std::string &error;
  // Of the walk: the entry of the folder, its path and the entries of the
  // folders below it.
  size_t folder;
  std::shared_ptr<const std::string> tree;
  std::unordered_map<std::string, size_t> folders;
  // The first entries of the files with several names, by device and file.
  std::map<std::pair<uint64_t, uint64_t>, size_t> links;
  uint64_t metadata; // the bytes counted by keep()
  std::shared_ptr<AttributeCache> cache;
};

} // unnamed namespace

bool collect(const CollectOptions &options, Collection &collection,
             std::string &error) {
  error.clear();
  return Collector(options, collection, error).run();
}

bool checkEmptyFiles(const Collection &collection, std::string &error) {
  uint8_t none = 0;

  for (const std::shared_ptr<const CollectedFile> &file :
       collection.emptyFiles) {
    if (!file->read(0, &none, 0, error))
      return false;
  }

  return true;
}

} // namespace diskimage
