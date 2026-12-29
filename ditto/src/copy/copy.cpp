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

#include "copy/copy.h"

#include <cerrno>
#include <set>

#include "common/base/platform/platform.h"
#include "common/base/platform/tree.h"
#include "common/base/util/file.h"
#include "common/base/util/text.h"
#include "copy/directory-output.h"
#include "copy/walker.h"

namespace copy {

namespace {

// The path with the links of the part that exists resolved.
std::string resolve(const std::string &path) {
  const std::string absolute = platform::getAbsolutePath(path);
  platform::FileInfo info;

  if (platform::getFileInfo(absolute, false, info))
    return util::getRealPath(absolute);

  const std::string parent = util::getDirName(absolute);

  if (parent == absolute)
    return absolute;

  return util::joinPath(resolve(parent), util::getBaseName(absolute));
}

bool getIdentity(const std::string &path, Identity &identity) {
  platform::FileInfo info;

  if (!platform::getFileInfo(path, true, info))
    return false;

  identity = Identity(info.device, info.file);
  return true;
}

// Whether 'path' is 'directory' or below it, going by the identities of the
// directories that exist, so that another name of 'directory' counts too.
bool isWithin(std::string path, const Identity &directory) {
  for (;;) {
    Identity identity;

    if (getIdentity(path, identity) && identity == directory)
      return true;

    const std::string parent = util::getDirName(path);

    if (parent == path || parent == ".")
      return false;

    path = parent;
  }
}

class IdentityCollector : public platform::TreeVisitor {
public:
  explicit IdentityCollector(std::set<Identity> &identities)
      : identities(identities) {}

  Action entry(const platform::TreeEntry &entry) override {
    identities.insert(Identity(entry.device, entry.file));
    return CONTINUE;
  }

  // What cannot be read is not copied either.
  bool failed(const std::string &, int) override { return true; }

private:
  std::set<Identity> &identities;
};

class Copier {
public:
  Copier(const program::Options &options, program::Console &console)
      : options(options), console(console) {}

  void run();

private:
  // The source files and directories that writing must not touch.
  void collectSources();
  void copyDirectory(const std::string &source, const std::string &path);
  void copyFile(const std::string &source, const std::string &path);

  const program::Options &options;
  program::Console &console;
  std::set<Identity> protectedSources;
};

void Copier::collectSources() {
  const std::string destination = resolve(options.destination);

  for (const std::string &argument : options.sources) {
    const std::string source = getSourcePath(argument);
    platform::FileInfo info;

    if (!platform::getFileInfo(source, true, info))
      continue;

    const std::string path = util::getRealPath(source);
    protectedSources.insert(Identity(info.device, info.file));

    // A source inside of the destination: nothing of it may be replaced
    // before it was read.
    Identity identity;

    if (info.type == platform::FILE_DIRECTORY &&
        getIdentity(destination, identity) && isWithin(path, identity)) {
      IdentityCollector collector(protectedSources);
      std::string error;
      platform::walkTree(path, collector, error);
    }
  }
}

void Copier::run() {
  collectSources();

  for (const std::string &argument : options.sources) {
    const std::string source = getSourcePath(argument);
    platform::FileInfo info;

    if (!platform::getFileInfo(source, true, info)) {
      console.error("Cannot get the real path for source '" + source + "'");
      continue;
    }

    const std::string path = util::getRealPath(source);

    if (info.type == platform::FILE_DIRECTORY)
      copyDirectory(source, path);
    else
      copyFile(source, path);
  }
}

void Copier::copyDirectory(const std::string &source,
                           const std::string &path) {
  const std::string &destination = options.destination;
  platform::FileInfo target, link;
  const bool exists = platform::getFileInfo(destination, true, target);

  if (!exists && platform::getFileInfo(destination, false, link)) {
    console.systemError(destination, EEXIST);
    return;
  }

  if (exists && target.type != platform::FILE_DIRECTORY) {
    console.error("Can't copy directory " + program::showPath(source) +
                  " into a file " + destination + ".");
    return;
  }

  Identity identity;

  if (!getIdentity(path, identity)) {
    console.systemError(program::showPath(source), errno);
    return;
  }

  if (isWithin(resolve(destination), identity)) {
    Identity other;

    if (getIdentity(destination, other) && other == identity)
      console.error(program::showPath(source) + " and " + destination +
                    " are identical (not copied).");
    else
      console.error(destination, "is inside of the source " + source +
                                     " (not copied)");

    return;
  }

  if (!exists) {
    const std::string parent =
        util::getDirName(platform::getAbsolutePath(destination));

    if (!util::makeDirectories(parent) ||
        !platform::makeDirectory(destination, 0700)) {
      console.systemError(program::showPath(destination), errno);
      return;
    }
  }

  platform::Directory base;

  if (!base.openRoot(util::getRealPath(destination))) {
    console.systemError(program::showPath(destination), errno);
    return;
  }

  DirectoryOutput output(console, base, program::showPath(destination),
                         !exists, protectedSources);
  Walker walker(options, &Policy::keeps, console, output);
  walker.announceSource(source);
  walker.walkTree(path, source);
}

void Copier::copyFile(const std::string &source, const std::string &path) {
  const std::string &destination = options.destination;
  platform::FileInfo target;
  const bool exists = platform::getFileInfo(destination, true, target);
  const bool slash = util::endsWith(destination, "/");
  const bool into = (exists && target.type == platform::FILE_DIRECTORY) ||
                    (!exists && slash);
  std::string directory = destination;
  // A link given as the source is copied under the name of the file.
  std::string name = util::getBaseName(path);
  std::string shown = program::showPath(destination);

  if (!into) {
    name = util::getBaseName(destination);
    directory = util::getDirName(destination);
    shown = program::showPath(directory);
  }

  while (shown.size() > 1 && shown.back() == '/')
    shown.pop_back();

  const std::string final = util::joinPath(directory, name);
  Identity from, to;

  if (getIdentity(path, from) && getIdentity(final, to) && from == to) {
    console.error(program::showPath(source) + " and " + destination +
                  " are identical (not copied).");
    return;
  }

  if (!platform::isValidDirectoryEntryName(name)) {
    console.systemError(program::showPath(destination), EISDIR);
    return;
  }

  platform::Directory base;

  if (!util::makeDirectories(platform::getAbsolutePath(directory)) ||
      !base.openRoot(util::getRealPath(directory))) {
    console.systemError(shown, errno);
    return;
  }

  DirectoryOutput output(console, base, shown, false, protectedSources);
  Walker walker(options, &Policy::keeps, console, output);
  walker.announceSource(source);
  walker.walkFile(path, source, name);
}

} // unnamed namespace

std::string getSourcePath(const std::string &source) {
  platform::FileInfo info;

  if (platform::getFileInfo(source, true, info) || errno != ENOTDIR)
    return source;

  std::string stripped = source;

  while (stripped.size() > 1 && stripped.back() == '/')
    stripped.pop_back();

  return platform::getFileInfo(stripped, true, info) ? stripped : source;
}

void copySources(const program::Options &options, program::Console &console) {
  Copier(options, console).run();
}

} // namespace copy
