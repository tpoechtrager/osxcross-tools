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

#include "copy/directory-output.h"

#include <algorithm>
#include <cerrno>

#include "common/base/platform/attributes.h"
#include "common/base/platform/platform.h"

namespace copy {

namespace {

const size_t BlockSize = 1024 * 1024;

// The owner is kept where the process may give it away.
bool isOwnerRefusal(int errorNumber) {
  return errorNumber == EPERM || errorNumber == EINVAL;
}

} // unnamed namespace

platform::Directory &DirectoryOutput::current() {
  return levels.empty() ? base : levels.back()->directory;
}

std::string DirectoryOutput::show(const Item &item) const {
  return item.relative.empty() ? display : display + "/" + item.relative;
}

bool DirectoryOutput::setAttributes(intptr_t handle,
                                    const Attributes &attributes,
                                    const std::string &path) {
  for (const platform::Attribute &attribute : attributes) {
    if (platform::writeHandleAttribute(handle, attribute.name,
                                       attribute.data))
      continue;

    if (errno == ENOTSUP) {
      console.warnOnce("attributes",
                       path + ": extended attributes are not supported here "
                              "and are not kept");
      return true;
    }

    console.systemError(path + ": " + attribute.name, errno);
    return false;
  }

  return true;
}

bool DirectoryOutput::enterDirectory(const Item &item,
                                     const Attributes &attributes) {
  // The root of a source is the destination directory itself.
  if (item.relative.empty()) {
    rootAttributes = attributes;
    return true;
  }

  std::unique_ptr<Level> level(new Level());
  level->attributes = attributes;
  platform::FileInfo info;

  if (current().getInfo(item.name, info)) {
    if (info.type != platform::FILE_DIRECTORY) {
      console.systemError(show(item), ENOTDIR);
      return false;
    }

    level->created = false;

    if (!current().openChild(item.name, level->directory)) {
      console.systemError(show(item), errno);
      return false;
    }
  } else {
    level->created = true;

    if (errno != ENOENT ||
        !current().makeChild(item.name, level->directory)) {
      console.systemError(show(item), errno);
      return false;
    }
  }

  Identity identity;

  if (!level->directory.getIdentity(identity.first, identity.second)) {
    console.systemError(show(item), errno);
    return false;
  }

  if (sources.count(identity)) {
    console.error(show(item), "is a source of this copy (not copied)");
    return false;
  }

  levels.push_back(std::move(level));
  return true;
}

void DirectoryOutput::unreadableDirectory(const Item &item) {
  platform::FileInfo info;
  platform::Directory child;

  if (!current().getInfo(item.name, info) && errno == ENOENT &&
      !current().makeChild(item.name, child))
    console.systemError(show(item), errno);
}

void DirectoryOutput::leaveDirectory(const Item &item) {
  const bool root = item.relative.empty();
  platform::Directory &directory = current();

  // A directory that was there keeps its mode, time and attributes.
  if (root ? created : levels.back()->created) {
    const Attributes &attributes =
        root ? rootAttributes : levels.back()->attributes;
    const std::string path = show(item);
    setAttributes(directory.handle, attributes, path);

    if (!directory.setOwner(item.info.uid, item.info.gid) &&
        !isOwnerRefusal(errno))
      console.systemError(path, errno);

    if (!directory.setMode(item.info.mode & 0777, false) ||
        !directory.setModificationTime(item.info.modificationTime,
                                       item.info.nanoseconds))
      console.systemError(path, errno);
  }

  if (!root)
    levels.pop_back();
}

bool DirectoryOutput::checkReplaced(const Item &item, platform::FileInfo &info,
                                    bool &exists) {
  exists = current().getInfo(item.name, info);

  if (!exists) {
    if (errno == ENOENT)
      return true;

    console.systemError(show(item), errno);
    return false;
  }

  if (info.type == platform::FILE_DIRECTORY) {
    console.systemError(show(item), EISDIR);
    return false;
  }

  if (sources.count(Identity(info.device, info.file))) {
    console.error(show(item), "is a source of this copy (not replaced)");
    return false;
  }

  return true;
}

bool DirectoryOutput::place(const Item &item, const std::string &name) {
  if (current().renameEntry(name, item.name))
    return true;

  console.systemError(show(item), errno);
  current().removeFile(name);
  return false;
}

bool DirectoryOutput::makeLink(const Item &item, const std::string &first) {
  platform::Directory from;

  if (!base.duplicate(from))
    return false;

  size_t start = 0;

  for (size_t end; (end = first.find('/', start)) != std::string::npos;
       start = end + 1) {
    platform::Directory child;

    if (!from.openChild(first.substr(start, end - start), child))
      return false;

    from.swap(child);
  }

  const std::string source = first.substr(start);
  platform::FileInfo sourceInfo, info;

  if (!from.getInfo(source, sourceInfo))
    return false;

  // Renaming a link over a name of the same file would leave both.
  if (current().getInfo(item.name, info) && info.device == sourceInfo.device &&
      info.file == sourceInfo.file)
    return true;

  std::string temporary;
  return current().makeTempHardLink(from, source, temporary) &&
         place(item, temporary);
}

bool DirectoryOutput::writeFile(const Item &item, const archive::Source &data,
                                const Attributes &attributes) {
  platform::FileWriter writer;
  std::string temporary;

  if (!current().makeTempFile(writer, temporary)) {
    console.systemError(show(item), errno);
    return false;
  }

  std::vector<uint8_t> block(BlockSize);
  std::string error;
  bool good = true;

  uint64_t at = 0;

  // size() may grow with a read; an empty file is read once for that.
  do {
    const size_t size = static_cast<size_t>(
        std::min<uint64_t>(BlockSize, data.size() - at));

    if (!data.read(at, block.data(), size, error)) {
      console.error(item.display, error);
      good = false;
    } else if (!writer.write(block.data(), size)) {
      console.systemError(show(item), errno);
      good = false;
    }

    at += size;
  } while (good && at < data.size());

  good = good && setAttributes(writer.handle, attributes, show(item));

  // The owner first: changing it can take away mode bits.
  if (good) {
    if (!platform::setFileOwner(writer, item.info.uid, item.info.gid) &&
        !isOwnerRefusal(errno))
      console.systemError(show(item), errno);

    if (!platform::setFileMode(writer, item.info.mode & 0777, false) ||
        !platform::setFileModificationTime(writer,
                                           item.info.modificationTime,
                                           item.info.nanoseconds) ||
        !writer.close()) {
      console.systemError(show(item), errno);
      good = false;
    }
  }

  if (!good) {
    writer.close();
    current().removeFile(temporary);
    return false;
  }

  return place(item, temporary);
}

Output::Outcome DirectoryOutput::file(const Item &item,
                                      const archive::Source &data,
                                      const Attributes &attributes) {
  platform::FileInfo info;
  bool exists = false;

  if (!checkReplaced(item, info, exists))
    return FAILED;

  const Identity identity(item.info.device, item.info.file);

  if (item.info.linkCount > 1) {
    const auto first = linked.find(identity);

    // Without a link the file is copied again.
    if (first != linked.end() && makeLink(item, first->second))
      return HARDLINKED;
  }

  if (!writeFile(item, data, attributes))
    return FAILED;

  if (item.info.linkCount > 1) {
    // The path below base: the directories of the source are those here.
    linked[identity] = item.relative;
  }

  return COPIED;
}

bool DirectoryOutput::symlink(const Item &item) {
  platform::FileInfo info;
  bool exists = false;

  if (!checkReplaced(item, info, exists))
    return false;

  std::string temporary;

  if (!current().makeTempSymlink(item.info.link, temporary)) {
    console.systemError(show(item), errno);
    return false;
  }

  if (!current().setSymlinkOwner(temporary, item.info.uid, item.info.gid) &&
      !isOwnerRefusal(errno))
    console.systemError(show(item), errno);

  return place(item, temporary);
}

} // namespace copy
