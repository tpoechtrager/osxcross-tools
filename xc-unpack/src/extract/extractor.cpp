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
 *  exception for OpenSSL; see xc-unpack/COPYING.                      *
 ***********************************************************************/

#include "extract/extractor.h"

#include <algorithm>
#include <cerrno>
#include <cstdio>

#include "common/base/util/format.h"
#include "extract/names.h"
#include "listing/listing.h"

namespace extract {

namespace {

// The size of the pieces in which a file is copied.
const size_t CopyPieceSize = 1u << 20;

// What a path costs in memory besides its bytes.
const uint64_t EntryOverhead = 64;

std::string quote(const std::string &path) {
  return "'" + listing::escape(path) + "'";
}

std::string systemError() { return platform::getErrorMessage(errno); }

// The permission bits that are set; the others are never.
unsigned permissionBits(const Entry &entry, unsigned fallback) {
  return entry.hasMode ? entry.mode & 0777 : fallback;
}

bool hasSpecialBits(const Entry &entry) {
  return entry.hasMode && (entry.mode & 07000) != 0;
}

} // unnamed namespace

Limits::Limits()
    : maxBytes(64ull << 30), maxEntries(50000000), maxDepth(1024),
      maxRetainedBytes(1ull << 30), maxLinkTarget(65536) {}

Extractor::Extractor(platform::Directory &root, const Limits &limits,
                     const std::vector<std::string> &selection)
    : root(root), limits(limits), selection(selection),
      matched(selection.size(), false), secondPass(false), entries(0),
      retained(0), bytes(0), files(0), directories(0), links(0), stripped(0),
      written(0), progress(nullptr), fileOpen(false), fileSize(0) {}

Extractor::~Extractor() { removeCurrent(); }

bool Extractor::check(const Entry &entry,
                      std::vector<std::string> &components,
                      std::string &error) const {
  std::string reason;

  if (!splitName(entry.path, components, reason)) {
    error = quote(entry.path) + ": " + reason;
    return false;
  }

  if (components.empty() && entry.type != Entry::DIRECTORY) {
    error = quote(entry.path) + ": the name is empty";
    return false;
  }

  if (components.size() > limits.maxDepth) {
    error = quote(entry.path) + ": the path is deeper than the limit of " +
            std::to_string(limits.maxDepth) + " directories";
    return false;
  }

  return true;
}

bool Extractor::scan(const Entry &entry, bool &selected, std::string &error) {
  std::vector<std::string> components;
  selected = false;

  if (!secondPass && ++entries > limits.maxEntries) {
    error = "the archive has more than " + std::to_string(limits.maxEntries) +
            " entries";
    return false;
  }

  if (!check(entry, components, error))
    return false;

  // The directory that is the root of the archive is the target.
  if (components.empty())
    return true;

  const std::string path = joinName(components, components.size());

  if (selection.empty()) {
    selected = true;
  } else {
    for (size_t i = 0; i < selection.size(); i++) {
      if (isSelectedBy(selection[i], path)) {
        selected = true;

        if (!secondPass)
          matched[i] = true;
      }
    }
  }

  if (selected && entry.type == Entry::OTHER) {
    error = quote(entry.path) + " is " +
            (entry.kind.empty() ? "a special file" : entry.kind) +
            ", which is not extracted";
    return false;
  }

  return true;
}

void Extractor::startSecondPass() { secondPass = true; }

bool Extractor::checkSelection(std::string &error) const {
  for (size_t i = 0; i < selection.size(); i++) {
    // The root selects everything and always matches.
    if (!matched[i] && !selection[i].empty()) {
      error = "no such entry: " + quote(selection[i]);
      return false;
    }
  }

  return true;
}

bool Extractor::retain(uint64_t size, std::string &error) {
  retained += size + EntryOverhead;

  if (retained > limits.maxRetainedBytes) {
    error = "the archive has too many directories and symbolic links to "
            "keep their names (limit " +
            std::to_string(limits.maxRetainedBytes) + " bytes)";
    return false;
  }

  return true;
}

bool Extractor::collision(const std::string &path, int errorNumber,
                          std::string &error) const {
  if (errorNumber == EEXIST || errorNumber == ENOTDIR) {
    error = quote(path) +
            " collides with an entry that was written before: the same path "
            "twice, a file and a directory with one name, or names that the "
            "file system treats as the same (case, Unicode form)";
  } else {
    error = "cannot create " + quote(path) + ": " +
            platform::getErrorMessage(errorNumber);
  }

  return false;
}

// Opens the directory that holds the last component of 'components', and
// creates the missing directories above it as private ones.
bool Extractor::openParent(const std::vector<std::string> &components,
                           bool create, std::string &error) {
  const size_t count = components.size() - 1;
  const std::string path = joinName(components, count);

  if (path == cachePath && (count == 0 || cache.isOpen()))
    return true;

  cache.close();
  cachePath.clear();

  if (count == 0)
    return true;

  platform::Directory current, next;
  platform::Directory *from = &root;
  std::string prefix;

  for (size_t i = 0; i < count; i++) {
    if (i != 0)
      prefix += '/';

    prefix += components[i];
    const bool known = created.find(prefix) != created.end();

    if (known) {
      if (!from->openChild(components[i], next)) {
        error = "cannot open " + quote(prefix) + ": " + systemError();
        return false;
      }
    } else {
      if (!create) {
        error = quote(prefix) + " was not created";
        return false;
      }

      if (!retain(prefix.size(), error))
        return false;

      if (!from->makeChild(components[i], next))
        return collision(prefix, errno, error);

      created[prefix] = DirectoryInfo();
      directories++;
    }

    current.swap(next);
    from = &current;
  }

  cache.swap(current);
  cachePath = path;
  return true;
}

bool Extractor::makeDirectory(const Entry &entry, std::string &error) {
  std::vector<std::string> components;

  if (!check(entry, components, error))
    return false;

  if (components.empty())
    return true;

  if (!openParent(components, true, error))
    return false;

  const std::string path = joinName(components, components.size());
  std::map<std::string, DirectoryInfo>::iterator it = created.find(path);

  if (it == created.end()) {
    platform::Directory child;

    if (!retain(path.size(), error))
      return false;

    if (!parent().makeChild(components.back(), child))
      return collision(path, errno, error);

    it = created.insert(std::make_pair(path, DirectoryInfo())).first;
    directories++;
  } else if (it->second.explicitEntry) {
    error = quote(entry.path) + " is a directory that is in the archive "
            "twice";
    return false;
  }

  it->second.explicitEntry = true;
  it->second.hasMode = entry.hasMode;
  it->second.mode = entry.mode & 0777;
  it->second.hasMtime = entry.hasMtime;
  it->second.mtime = entry.mtime;

  if (hasSpecialBits(entry))
    stripped++;

  return true;
}

bool Extractor::makeSymlink(const Entry &entry, std::string &error) {
  std::vector<std::string> components;

  if (!check(entry, components, error))
    return false;

  if (components.empty()) {
    error = quote(entry.path) + ": the name is empty";
    return false;
  }

  if (entry.link.empty() || entry.link.size() > limits.maxLinkTarget ||
      entry.link.find('\0') != std::string::npos) {
    error = quote(entry.path) + ": the symbolic link target is " +
            (entry.link.empty() ? "empty"
                                : entry.link.size() > limits.maxLinkTarget
                                      ? "too long"
                                      : "not valid");
    return false;
  }

  Link link;
  link.path = joinName(components, components.size());
  link.target = entry.link;
  link.hasMtime = entry.hasMtime;
  link.mtime = entry.mtime;

  if (!retain(link.path.size() + link.target.size(), error))
    return false;

  deferred.push_back(link);
  links++;
  return true;
}

bool Extractor::createFile(const Entry &entry, std::string &error) {
  std::vector<std::string> components;

  if (!check(entry, components, error))
    return false;

  if (components.empty()) {
    error = quote(entry.path) + ": the name is empty";
    return false;
  }

  if (!openParent(components, true, error))
    return false;

  if (!parent().createFile(components.back(), writer))
    return collision(joinName(components, components.size()), errno, error);

  fileOpen = true;
  fileName = components.back();
  fileSize = entry.size;
  files++;

  if (progress != nullptr)
    progress->update(files, written);

  return true;
}

bool Extractor::beginFile(const Entry &entry, bool writeHere,
                          const std::vector<Entry> &more,
                          std::string &error) {
  if (fileOpen) {
    error = "internal error: a file is still open";
    return false;
  }

  std::vector<Entry> targets;

  if (writeHere)
    targets.push_back(entry);

  targets.insert(targets.end(), more.begin(), more.end());

  if (targets.empty()) {
    error = "internal error: no file to write";
    return false;
  }

  const uint64_t count = targets.size();

  if (bytes > limits.maxBytes ||
      (entry.size != 0 && (count > UINT64_MAX / entry.size ||
                           entry.size * count > limits.maxBytes - bytes))) {
    error = quote(entry.path) + " would make the output larger than the "
            "limit of " + std::to_string(limits.maxBytes) +
            " bytes (--max-size)";
    return false;
  }

  bytes += entry.size * count;
  primary = targets[0];
  primary.size = entry.size;
  copies.assign(targets.begin() + 1, targets.end());

  for (Entry &copy : copies)
    copy.size = entry.size;

  return createFile(primary, error);
}

bool Extractor::write(const uint8_t *data, size_t size, std::string &error) {
  if (!fileOpen) {
    error = "internal error: no file is open";
    return false;
  }

  if (writer.getWritten() + size > fileSize) {
    error = quote(primary.path) + " has more data than its size";
    removeCurrent();
    return false;
  }

  if (!writer.write(data, size)) {
    error = "cannot write " + quote(primary.path) + ": " + systemError();
    removeCurrent();
    return false;
  }

  written += size;

  if (progress != nullptr)
    progress->update(files, written);

  return true;
}

// Sets mode and time through the descriptor and closes the file.
bool Extractor::finishFile(const Entry &entry, std::string &error) {
  if (hasSpecialBits(entry))
    stripped++;

  if (!platform::setFileMode(writer, permissionBits(entry, 0666))) {
    error = "cannot set the mode of " + quote(entry.path) + ": " +
            systemError();
    return false;
  }

  if (entry.hasMtime &&
      !platform::setFileModificationTime(writer, entry.mtime)) {
    error = "cannot set the time of " + quote(entry.path) + ": " +
            systemError();
    return false;
  }

  if (!writer.close()) {
    error = "cannot write " + quote(entry.path) + ": " + systemError();
    return false;
  }

  return true;
}

bool Extractor::copyTo(const platform::FileReader &source, const Entry &entry,
                       std::string &error) {
  if (!createFile(entry, error))
    return false;

  std::vector<uint8_t> buffer(
      static_cast<size_t>(std::min<uint64_t>(CopyPieceSize, fileSize)));

  for (uint64_t offset = 0; offset < fileSize;) {
    const size_t want = static_cast<size_t>(
        std::min<uint64_t>(buffer.size(), fileSize - offset));
    size_t count = 0;

    if (!source.read(offset, buffer.data(), want, count) || count != want) {
      error = "cannot read " + quote(primary.path) + " again to copy it";
      removeCurrent();
      return false;
    }

    if (!writer.write(buffer.data(), want)) {
      error = "cannot write " + quote(entry.path) + ": " + systemError();
      removeCurrent();
      return false;
    }

    offset += want;
    written += want;

    if (progress != nullptr)
      progress->update(files, written);
  }

  if (!finishFile(entry, error)) {
    removeCurrent();
    return false;
  }

  fileOpen = false;
  return true;
}

bool Extractor::endFile(std::string &error) {
  if (!fileOpen) {
    error = "internal error: no file is open";
    return false;
  }

  if (writer.getWritten() != fileSize) {
    error = quote(primary.path) + " has less data than its size";
    removeCurrent();
    return false;
  }

  // The copies read the file again. It is still private (0600), and the
  // descriptor stays valid when the mode is set.
  platform::FileReader reader;

  if (!copies.empty() && !parent().openFile(fileName, reader)) {
    error = "cannot read " + quote(primary.path) + " again to copy it: " +
            systemError();
    removeCurrent();
    return false;
  }

  if (!finishFile(primary, error)) {
    removeCurrent();
    return false;
  }

  fileOpen = false;
  const std::vector<Entry> pending(copies);
  copies.clear();

  for (const Entry &copy : pending) {
    if (!copyTo(reader, copy, error))
      return false;
  }

  return true;
}

void Extractor::removeCurrent() {
  if (!fileOpen)
    return;

  writer.close();
  fileOpen = false;
  parent().removeFile(fileName);
}

bool Extractor::finish(std::string &error) {
  if (fileOpen) {
    error = "internal error: a file is still open";
    return false;
  }

  for (const Link &link : deferred) {
    std::vector<std::string> components;
    std::string reason;
    splitName(link.path, components, reason);

    if (!openParent(components, true, error))
      return false;

    if (!parent().makeSymlink(link.target, components.back()))
      return collision(link.path, errno, error);

    // Not every system and file system can set the time of a link.
    if (link.hasMtime &&
        !parent().setSymlinkModificationTime(components.back(), link.mtime) &&
        errno != ENOSYS && errno != EOPNOTSUPP && errno != ENOTSUP) {
      error = "cannot set the time of " + quote(link.path) + ": " +
              systemError();
      return false;
    }
  }

  deferred.clear();
  cache.close();
  cachePath.clear();

  // Directories with an entry of their own, the deepest first, so that a
  // mode without access does not stop the ones below it.
  std::vector<std::pair<size_t, std::string> > order;

  for (const std::pair<const std::string, DirectoryInfo> &item : created) {
    if (item.second.explicitEntry)
      order.push_back(std::make_pair(
          static_cast<size_t>(std::count(item.first.begin(),
                                         item.first.end(), '/')),
          item.first));
  }

  std::sort(order.begin(), order.end(),
            [](const std::pair<size_t, std::string> &a,
               const std::pair<size_t, std::string> &b) {
              return a.first > b.first;
            });

  for (const std::pair<size_t, std::string> &item : order) {
    const DirectoryInfo &info = created[item.second];
    std::vector<std::string> components;
    std::string reason;
    splitName(item.second, components, reason);
    platform::Directory current, next;
    platform::Directory *from = &root;

    for (const std::string &component : components) {
      if (!from->openChild(component, next)) {
        error = "cannot open " + quote(item.second) + ": " + systemError();
        return false;
      }

      current.swap(next);
      from = &current;
    }

    if (!current.setMode(info.hasMode ? info.mode : 0777)) {
      error = "cannot set the mode of " + quote(item.second) + ": " +
              systemError();
      return false;
    }

    if (info.hasMtime && !current.setModificationTime(info.mtime)) {
      error = "cannot set the time of " + quote(item.second) + ": " +
              systemError();
      return false;
    }
  }

  return checkSelection(error);
}

std::string Extractor::summary() const {
  char text[160];
  snprintf(text, sizeof(text),
           "Extracted %llu files, %llu directories, %llu symbolic links (%s)",
           static_cast<unsigned long long>(files),
           static_cast<unsigned long long>(directories),
           static_cast<unsigned long long>(links),
           util::formatBytes(bytes).c_str());
  return text;
}

std::string Extractor::strippedNote() const {
  if (stripped == 0)
    return std::string();

  return "The setuid, setgid or sticky bits of " + std::to_string(stripped) +
         " entries were not set";
}

} // namespace extract
