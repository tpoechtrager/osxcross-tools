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
 *  exception for OpenSSL; see xc-sdk-gen/COPYING.                     *
 ***********************************************************************/

#include "extract/router.h"

#include <algorithm>

#include "sdk/path.h"

namespace extract {

// Mode, owner and time of an entry as the tarball gets them.
void Router::normalize(archive::TarEntry &entry, int64_t mtime) const {
  if (!options.reproducible) {
    entry.mtime = mtime;
    return;
  }

  bool executable = (entry.mode & 0111) != 0;
  entry.uid = 0;
  entry.gid = 0;
  entry.user.clear();
  entry.group.clear();

  if (entry.type == archive::TarEntry::DIRECTORY ||
      entry.type == archive::TarEntry::SYMLINK || executable)
    entry.mode = 0755;
  else
    entry.mode = 0644;

  int64_t limit = options.hasSourceDateEpoch ? options.sourceDateEpoch
                                             : ReproducibleTime;
  // Without SOURCE_DATE_EPOCH, all entries have the one time; with it, none
  // is later.
  entry.mtime = options.hasSourceDateEpoch ? std::min(mtime, limit) : limit;
}

archive::TarEntry Router::tarEntry(const Target &target,
                                   const std::string &rest,
                                   const archive::CpioEntry &e) const {
  archive::TarEntry entry;
  entry.path = rest.empty() ? target.plan->name
                            : target.plan->name + "/" + rest;
  entry.mode = e.mode & 07777;
  entry.uid = e.uid;
  entry.gid = e.gid;
  entry.size = e.size;
  entry.type = e.isDirectory() ? archive::TarEntry::DIRECTORY
                               : e.isSymlink() ? archive::TarEntry::SYMLINK
                                               : archive::TarEntry::FILE;
  normalize(entry, static_cast<int64_t>(e.mtime));
  return entry;
}

namespace {

// False for a path inside an SDK that could leave it: an absolute path or a
// ".." component. The names of the entries come from the input.
bool isContained(const std::string &rest) {
  if (!rest.empty() && rest[0] == '/')
    return false;

  size_t start = 0;

  while (start <= rest.size()) {
    size_t slash = rest.find('/', start);

    if (slash == std::string::npos)
      slash = rest.size();

    if (rest.compare(start, slash - start, "..") == 0 && slash - start == 2)
      return false;

    start = slash + 1;
  }

  return true;
}

} // unnamed namespace

archive::CpioHandler::Action Router::entry(const archive::CpioEntry &e) {
  open = false;
  symlink = false;
  active.clear();

  if (failed)
    return STOP;

  if (!e.isDirectory() && !e.isRegular() && !e.isSymlink())
    return SKIP_DATA;

  // The tarballs that the entry goes to: the SDK that it is in, and the
  // SDKs of hard links for which this entry has the data.
  std::vector<Destination> destinations;
  const sdk::Location location = sdk::classify(e.name);

  if (location.kind == sdk::Location::SDK_ENTRY && location.app == app &&
      !index.linkMembers.count(e.headerOffset)) {
    auto it = routes.find(location.platform + '\0' + location.sdk);

    if (it != routes.end()) {
      Target &target = *targets[it->second];

      if (!location.rest.empty() || e.isDirectory()) {
        Destination destination;
        destination.target = &target;
        destination.rest = location.rest;
        destinations.push_back(destination);

        // The time of the SDK directory is used for directories that the
        // tarball adds.
        if (location.rest.empty())
          target.rootTime = static_cast<int64_t>(e.mtime);
      }
    }
  }

  if (e.isRegular()) {
    auto links = index.linkTargets.find(e.headerOffset);

    if (links != index.linkTargets.end()) {
      for (const LinkTarget &link : links->second) {
        Destination destination;
        destination.target = byDirectory[link.directory];
        destination.rest = link.rest;

        if (destination.target != nullptr)
          destinations.push_back(destination);
      }
    }
  }

  std::string error;

  for (const Destination &destination : destinations) {
    Target &target = *destination.target;
    const std::string &rest = destination.rest;

    if (!isContained(rest)) {
      fail("unsafe path in the input: " + e.name);
      return STOP;
    }

    if (e.isDirectory()) {
      if (target.wanted.count(rest))
        target.seen.insert(rest);
    } else if (target.replaced.count(rest)) {
      // The toolchain has a file with this path, which wins.
      continue;
    }

    Active entry;
    entry.target = &target;
    entry.entry = tarEntry(target, rest, e);
    entry.deferred = false;

    for (const Active &other : active) {
      if (other.target == &target)
        entry.deferred = true;
    }

    active.push_back(entry);
  }

  if (active.empty())
    return SKIP_DATA;

  if (e.linkWithoutData) {
    fail(e.name + " is a hard link without data, which is not supported");
    return STOP;
  }

  held.clear();

  if (e.isSymlink()) {
    if (e.size > MaxLinkTargetSize) {
      fail("the target of the symbolic link " + e.name + " has " +
           std::to_string(e.size) + " bytes, which is too long");
      return STOP;
    }

    // The target of the link is the data of the entry; the tar header needs
    // it first.
    linkText.clear();
    symlink = true;
    return READ_DATA;
  }

  for (const Active &item : active) {
    if (item.deferred && e.isRegular() && e.size > MaxHeldFileSize) {
      fail("the hard-linked file " + e.name + " is larger than expected");
      return STOP;
    }
  }

  for (Active &item : active) {
    if (!item.deferred && !item.target->file->tar().begin(item.entry, error)) {
      fail(error);
      return STOP;
    }
  }

  open = true;
  return e.isRegular() && e.size != 0 ? READ_DATA : SKIP_DATA;
}

// A tar writer only knows that its sink failed; the file knows why (the disk
// is full, a block could not be compressed) and which file it is.
bool Router::fail(const std::string &text) {
  if (!failed) {
    error = text;

    for (const std::unique_ptr<Target> &target : targets) {
      const std::string reason =
          target->file != nullptr ? target->file->failureText() : std::string();

      if (!reason.empty()) {
        error = reason;
        break;
      }
    }
  }

  failed = true;
  return false;
}

bool Router::data(const archive::CpioEntry &, const uint8_t *bytes,
                  size_t size) {
  if (symlink) {
    linkText.append(reinterpret_cast<const char *>(bytes), size);
    return true;
  }

  std::string error;
  bool keep = false;

  for (Active &item : active) {
    if (item.deferred)
      keep = true;
    else if (!item.target->file->tar().write(bytes, size, error))
      return fail(error);
  }

  if (keep)
    held.insert(held.end(), bytes, bytes + size);

  return true;
}

bool Router::entryEnd(const archive::CpioEntry &) {
  std::string error;

  if (symlink) {
    symlink = false;

    for (Active &item : active) {
      item.entry.link = linkText;

      if (!item.target->file->tar().begin(item.entry, error) ||
          !item.target->file->tar().end(error))
        return fail(error);
    }

    return true;
  }

  if (open) {
    open = false;

    for (Active &item : active) {
      if (!item.deferred && !item.target->file->tar().end(error))
        return fail(error);
    }

    for (Active &item : active) {
      archive::TarWriter &tar = item.target->file->tar();

      if (item.deferred &&
          (!tar.begin(item.entry, error) ||
           (!held.empty() && !tar.write(held.data(), held.size(), error)) ||
           !tar.end(error)))
        return fail(error);
    }

    held.clear();
  }

  return true;
}

// Adds what the toolchain gives to an SDK: the directories that gen_
// sdk_package.sh makes, and the files and directories that it copies.
bool Router::finishTarget(Target &target) {
  std::string error;
  archive::TarWriter &tar = target.file->tar();
  std::set<std::string> made;

  // A directory, and the ones above it that are not there yet.
  auto makeDirectory = [&](const std::string &path, const archive::TarEntry *
                                                        from) -> bool {
    std::vector<std::string> chain = sdk::parentDirectories(path);
    chain.push_back(path);

    for (const std::string &dir : chain) {
      if (target.seen.count(dir) || made.count(dir))
        continue;

      archive::TarEntry entry;
      entry.type = archive::TarEntry::DIRECTORY;
      entry.path = target.plan->name + "/" + dir;
      entry.mode = 0755;

      if (from && dir == path) {
        entry = *from;
        entry.path = target.plan->name + "/" + dir;
      }

      normalize(entry, from && dir == path ? entry.mtime : target.rootTime);
      made.insert(dir);

      if (!tar.begin(entry, error) || !tar.end(error))
        return fail(error);
    }

    return true;
  };

  for (const std::string &dir : target.additions.directories) {
    if (!makeDirectory(dir, nullptr))
      return false;
  }

  for (const sdk::Addition &addition : target.additions.items) {
    const sdk::ToolchainEntry &source = *addition.entry;
    archive::TarEntry entry;
    entry.mode = source.mode;
    entry.uid = source.uid;
    entry.gid = source.gid;
    entry.path = target.plan->name + "/" + addition.target;

    if (!isContained(addition.target))
      return fail("unsafe path in the input: " + source.path);

    if (source.type == sdk::ToolchainEntry::DIRECTORY) {
      // An existing directory of the SDK keeps its own mode, as cp does.
      entry.type = archive::TarEntry::DIRECTORY;
      entry.mtime = source.mtime;

      if (!makeDirectory(addition.target, &entry))
        return false;

      continue;
    }

    if (source.linkWithoutData)
      return fail(source.path + " of the toolchain is a hard link without "
                  "data, which is not supported");

    for (const std::string &parent : sdk::parentDirectories(addition.target)) {
      if (!makeDirectory(parent, nullptr))
        return false;
    }

    entry.mtime = source.mtime;

    if (source.type == sdk::ToolchainEntry::SYMLINK) {
      entry.type = archive::TarEntry::SYMLINK;
      entry.link = source.link;
    } else {
      entry.type = archive::TarEntry::FILE;
      entry.size = source.data.size();
    }

    normalize(entry, source.mtime);

    if (!tar.begin(entry, error))
      return fail(error);

    if (source.type == sdk::ToolchainEntry::FILE &&
        !source.data.empty() &&
        !tar.write(source.data.data(), source.data.size(), error))
      return fail(error);

    if (!tar.end(error))
      return fail(error);
  }

  return true;
}

std::vector<std::unique_ptr<Target> > makeTargets(const Index &index,
                                                  const Plan &plan) {
  std::vector<std::unique_ptr<Target> > targets;
  std::shared_ptr<std::vector<sdk::ToolchainEntry> > toolchain(
      new std::vector<sdk::ToolchainEntry>);

  for (const ToolchainItem &item : index.toolchain) {
    if (item.app == plan.app)
      toolchain->push_back(item.entry);
  }

  for (const OutputPlan &output : plan.outputs) {
    // An installer package is copied as it is, not packed.
    if (output.package)
      continue;

    std::unique_ptr<Target> target(new Target);
    target->plan = &output;
    target->directory = output.directory;
    target->source = toolchain;
    target->additions =
        sdk::planAdditions(*toolchain, output.libcxx, output.man);

    for (const sdk::Addition &addition : target->additions.items) {
      if (addition.entry->type != sdk::ToolchainEntry::DIRECTORY)
        target->replaced.insert(addition.target);
      else
        target->wanted.insert(addition.target);
    }

    for (const std::string &dir : target->additions.directories) {
      target->wanted.insert(dir);

      for (const std::string &parent : sdk::parentDirectories(dir))
        target->wanted.insert(parent);
    }

    for (const sdk::Addition &addition : target->additions.items) {
      for (const std::string &parent :
           sdk::parentDirectories(addition.target))
        target->wanted.insert(parent);
    }

    targets.push_back(std::move(target));
  }

  return targets;
}

} // namespace extract
