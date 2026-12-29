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

#include "archive/apple-doubles.h"

#include <algorithm>
#include <cerrno>

#include "common/base/platform/attributes.h"
#include "common/base/platform/platform.h"
#include "common/formats/archive/apple-double.h"
#include "common/formats/extract/names.h"

namespace archive {

namespace {

const char Sequester[] = "__MACOSX";

// The components of a name; empty for one that the extractor refuses.
std::vector<std::string> split(const std::string &name) {
  std::vector<std::string> components;
  std::string reason;

  if (!unpack::splitName(name, components, reason))
    components.clear();

  return components;
}

std::string canonical(const std::string &name) {
  const std::vector<std::string> components = split(name);
  return unpack::joinName(components, components.size());
}

// Opens the file or directory at 'path' below 'root', a name at a time.
bool openBelow(platform::Directory &root, const std::string &path,
               bool directory, platform::Directory &parent,
               platform::FileReader &reader, intptr_t &handle) {
  const std::vector<std::string> components = split(path);

  if (components.empty() || !root.duplicate(parent))
    return false;

  for (size_t i = 0; i + 1 < components.size() + (directory ? 1 : 0); i++) {
    platform::Directory child;

    if (!parent.openChild(components[i], child))
      return false;

    parent.swap(child);
  }

  if (directory) {
    handle = parent.handle;
    return true;
  }

  if (!parent.openFile(components.back(), reader))
    return false;

  handle = reader.handle;
  return true;
}

const char QuarantineName[] = "com.apple.quarantine";
const uint8_t QuarantinePrefix[] = {'q', '/'};

bool hasPrefix(const std::vector<uint8_t> &data) {
  return data.size() >= sizeof(QuarantinePrefix) &&
         std::equal(QuarantinePrefix,
                    QuarantinePrefix + sizeof(QuarantinePrefix), data.begin());
}

} // unnamed namespace

void encodeQuarantine(std::vector<platform::Attribute> &attributes) {
  for (platform::Attribute &attribute : attributes) {
    if (attribute.name != QuarantineName || hasPrefix(attribute.data))
      continue;

    attribute.data.insert(attribute.data.begin(), QuarantinePrefix,
                          QuarantinePrefix + sizeof(QuarantinePrefix));
    attribute.data.push_back(0);
  }
}

void decodeQuarantine(std::vector<platform::Attribute> &attributes) {
  for (platform::Attribute &attribute : attributes) {
    if (attribute.name != QuarantineName || !hasPrefix(attribute.data))
      continue;

    attribute.data.erase(attribute.data.begin(),
                         attribute.data.begin() + sizeof(QuarantinePrefix));

    while (!attribute.data.empty() && attribute.data.back() == 0)
      attribute.data.pop_back();
  }
}

bool AppleDoubles::isCandidate(const std::string &name) {
  const std::vector<std::string> components = split(name);
  return !components.empty() && components.back().size() > 2 &&
         components.back().compare(0, 2, "._") == 0;
}

void AppleDoubles::note(const std::string &name, unpack::Entry::Type type,
                        uint64_t device, uint64_t file) {
  const std::string path = canonical(name);

  if (!path.empty())
    entries[path] = Node{type, std::make_pair(device, file)};
}

bool AppleDoubles::keep(const std::string &name,
                        const std::vector<uint8_t> &data,
                        std::string &error) {
  if (data.size() > MaxSize || total + data.size() > MaxTotalSize) {
    error = name + ": the AppleDouble files are too large";
    return false;
  }

  total += data.size();
  candidates[canonical(name)] = data;
  return true;
}

void AppleDoubles::match() {
  for (const auto &candidate : candidates) {
    std::vector<std::string> components = split(candidate.first);

    if (components.empty())
      continue;

    components.back().erase(0, 2);

    if (components.size() > 1 && components.front() == Sequester)
      components.erase(components.begin());

    const std::string owner =
        unpack::joinName(components, components.size());
    const auto found = entries.find(owner);
    std::vector<platform::Attribute> attributes;

    if (found == entries.end() ||
        (found->second.type != unpack::Entry::FILE &&
         found->second.type != unpack::Entry::DIRECTORY) ||
        !parseAppleDouble(candidate.second, attributes))
      continue;

    merged[candidate.first] = Double{owner, candidate.second};
  }

  candidates.clear();

  // The directories of __MACOSX in which everything is merged.
  std::set<std::string> used, needed;

  for (const auto &entry : entries) {
    const std::vector<std::string> components = split(entry.first);

    if (components.empty() || components.front() != Sequester ||
        entry.second.type == unpack::Entry::DIRECTORY)
      continue;

    std::set<std::string> &set = merged.count(entry.first) ? used : needed;

    for (size_t i = 1; i < components.size(); i++)
      set.insert(unpack::joinName(components, i));
  }

  for (const std::string &directory : used) {
    if (!needed.count(directory))
      skipped.insert(directory);
  }

  // Also those below them that are empty.
  for (const auto &entry : entries) {
    if (entry.second.type == unpack::Entry::DIRECTORY &&
        skipped.count(Sequester) && !needed.count(entry.first) &&
        entry.first.compare(0, sizeof(Sequester), "__MACOSX/") == 0)
      skipped.insert(entry.first);
  }
}

bool AppleDoubles::isMerged(const std::string &name) const {
  const std::string path = canonical(name);
  return merged.count(path) || skipped.count(path);
}

int AppleDoubles::set(platform::Directory &root, const Double &item) const {
  const bool directory =
      entries.at(item.owner).type == unpack::Entry::DIRECTORY;
  platform::Directory parent;
  platform::FileReader reader;
  intptr_t handle = -1;

  if (!openBelow(root, item.owner, directory, parent, reader, handle))
    return errno;

  std::vector<platform::Attribute> attributes;
  parseAppleDouble(item.data, attributes);
  decodeQuarantine(attributes);
  int failure = 0;
  // Writing a resource fork changes the time of a file on macOS.
  platform::FileInfo before;
  const bool timed = !directory && reader.getInfo(before);

  for (const platform::Attribute &attribute : attributes) {
    if (!platform::writeHandleAttribute(handle, attribute.name,
                                        attribute.data))
      failure = errno;
  }

  if (timed) {
    const int64_t second = 1000000000;
    int64_t seconds = before.modificationTime / second;
    int64_t rest = before.modificationTime % second;

    if (rest < 0) {
      seconds--;
      rest += second;
    }

    if (!platform::setFileModificationTime(reader, seconds,
                                           static_cast<uint32_t>(rest)))
      failure = errno;
  }

  return failure;
}

bool AppleDoubles::apply(platform::Directory &root,
                         unpack::Extractor &extractor,
                         program::Console &console, std::string &error) {
  for (const auto &item : merged) {
    if (entries.at(item.second.owner).file.second)
      continue;

    const int failure = set(root, item.second);

    if (!failure)
      continue;

    console.warnOnce("apple-double",
                     item.second.owner + ": cannot set the extended "
                     "attributes (" + platform::getErrorMessage(failure) +
                     "); such AppleDouble files are extracted as files");

    unpack::Entry entry;
    entry.path = item.first;
    entry.hasMode = true;
    entry.mode = 0644;
    entry.size = item.second.data.size();

    if (!extractor.beginFile(entry, true, std::vector<unpack::Entry>(),
                             error) ||
        !extractor.write(item.second.data.data(), item.second.data.size(),
                         error) ||
        !extractor.endFile(error))
      return false;
  }

  return true;
}

void AppleDoubles::applyLinked(platform::Directory &root,
                               program::Console &console) {
  for (const auto &item : merged) {
    if (!entries.at(item.second.owner).file.second)
      continue;

    const int failure = set(root, item.second);

    if (failure)
      console.error(item.second.owner,
                    "cannot set the extended attributes (" +
                        platform::getErrorMessage(failure) + ")");
  }
}

} // namespace archive
