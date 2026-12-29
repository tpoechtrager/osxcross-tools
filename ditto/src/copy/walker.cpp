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

#include "copy/walker.h"

#include <algorithm>
#include <cerrno>
#include <ctime>
#include <memory>

#include "common/base/platform/platform.h"
#include "common/base/util/file.h"
#include "common/base/util/text.h"
#include "filter/arch.h"

namespace copy {

namespace {

// An open regular file as an archive::Source of the size that it had when it
// was opened.
class ReaderSource : public archive::Source {
public:
  explicit ReaderSource(const platform::FileReader &reader) : reader(reader) {}

  uint64_t size() const override { return reader.getSize(); }

  bool read(uint64_t offset, uint8_t *buffer, size_t size,
            std::string &error) const override {
    size_t count = 0;

    if (!reader.read(offset, buffer, size, count)) {
      error = platform::getErrorMessage(errno);
      return false;
    }

    if (count != size) {
      error = "the file changed while it was read";
      return false;
    }

    return true;
  }

private:
  const platform::FileReader &reader;
};

// Files that network file systems leave behind.
bool isLeftover(const std::string &name) {
  return util::startsWith(name, ".nfs") ||
         util::startsWith(name, ".afpDeleted");
}

} // unnamed namespace

class Walker::Visitor : public platform::TreeVisitor {
public:
  Visitor(Walker &walker, const std::string &root, const std::string &source)
      : walker(walker), path(root),
        base(program::showPath(source) + "/./"), source(source),
        entered(false) {}

  Item makeItem(const platform::TreeEntry &entry) const {
    Item item;
    item.info = entry;
    item.name = entry.name;
    item.relative = entry.path;
    item.display = entry.path.empty() ? program::showPath(source)
                                      : base + entry.path;
    return item;
  }

  bool root(const platform::TreeEntry &entry) override {
    platform::Directory directory;
    const Item item = makeItem(entry);
    Attributes attributes;

    if (!directory.openRoot(path) ||
        !readAttributes(directory.handle, walker.options.policy,
                        walker.filter, attributes)) {
      walker.console.systemError(item.display, errno);
      return false;
    }

    walker.rootDevice = entry.device;
    rootEntry = entry;
    entered = walker.output.enterDirectory(item, attributes);
    return entered;
  }

  Action entry(const platform::TreeEntry &entry) override {
    const Item item = makeItem(entry);

    if (isLeftover(entry.name) || !walker.isListed(entry.path) ||
        walker.excluded.count(std::make_pair(entry.device, entry.file)))
      return SKIP;

    switch (entry.type) {
    case platform::FILE_DIRECTORY: {
      if (walker.options.oneFileSystem && entry.device != walker.rootDevice)
        return SKIP;

      platform::Directory directory;
      Attributes attributes;

      if (!entry.directory->openChild(entry.name, directory) ||
          !readAttributes(directory.handle, walker.options.policy,
                          walker.filter, attributes)) {
        walker.console.systemError(item.display, errno);
        walker.output.unreadableDirectory(item);
        return SKIP;
      }

      return walker.output.enterDirectory(item, attributes) ? CONTINUE : SKIP;
    }
    case platform::FILE_REGULAR:
      walker.visitFile(*entry.directory, entry.name, item);
      break;
    case platform::FILE_SYMLINK:
      walker.console.progress(2, "copying symlink ./" + entry.path + " ... ");

      if (walker.output.symlink(item))
        walker.console.progress(2, "linked ./" + entry.path);

      break;
    default:
      walker.visitSpecial(item);
      break;
    }

    return CONTINUE;
  }

  void leave(const platform::TreeEntry &entry) override {
    walker.output.leaveDirectory(makeItem(entry));
  }

  bool failed(const std::string &failedPath, int errorNumber) override {
    std::string shown = failedPath;

    if (util::startsWith(failedPath, path + "/"))
      shown = base + failedPath.substr(path.size() + 1);

    walker.console.systemError(shown, errorNumber);
    return true;
  }

  // walkTree() does not leave the root.
  void leaveRoot() {
    if (entered)
      walker.output.leaveDirectory(makeItem(rootEntry));
  }

private:
  Walker &walker;
  const std::string path;
  const std::string base;
  const std::string source;
  platform::TreeEntry rootEntry;
  bool entered;
};

bool Walker::isListed(const std::string &relative) const {
  return options.bom.empty() || options.bomPaths.count(relative);
}

void Walker::announceSource(const std::string &source) {
  if (options.verbosity > 1)
    console.progress(2, ">>> Copying " + source + " ");
  else
    console.progress(1, "Copying " + source + " ");
}

void Walker::walkTree(const std::string &root, const std::string &source) {
  Visitor visitor(*this, root, source);
  std::string error;

  if (!platform::walkTree(root, visitor, error))
    console.error(error);

  visitor.leaveRoot();
}

void Walker::walkFile(const std::string &path, const std::string &source,
                      const std::string &name) {
  Item item;
  item.display = program::showPath(source);
  item.name = name;
  item.relative = name;

  platform::Directory directory;
  const std::string base = util::getBaseName(path);

  if (!platform::getTreeEntry(path, false, item.info) ||
      !directory.openRoot(util::getDirName(path))) {
    console.systemError(item.display, errno);
    return;
  }

  // The directory and the name of the source, as for the entries of a tree.
  item.info.directory = &directory;
  item.info.name = base;

  if (!isListed(name) ||
      excluded.count(std::make_pair(item.info.device, item.info.file)))
    return;

  if (item.info.type == platform::FILE_REGULAR)
    visitFile(directory, base, item);
  else
    visitSpecial(item);
}

void Walker::visitFile(platform::Directory &directory, const std::string &name,
                       const Item &item) {
  console.progress(2, "copying file ./" + item.relative + " ... ");
  platform::FileReader reader;
  Attributes attributes;

  if (!directory.openFile(name, reader) ||
      !readAttributes(reader.handle, options.policy, filter, attributes)) {
    console.systemError(item.display, errno);
    return;
  }

  const ReaderSource data(reader);
  std::unique_ptr<archive::Source> thinned;
  Item written = item;

  if (!options.cpus.empty()) {
    std::string error;

    switch (filter::thin(data, options.cpus, thinned, error)) {
    case filter::UNCHANGED:
      break;
    case filter::THINNED:
      // As a new file.
      written.info.modificationTime = time(nullptr);
      written.info.nanoseconds = 0;
      break;
    case filter::EXCLUDED:
      console.warning(item.display + ": left out, it has none of the wanted "
                                     "architectures");
      return;
    case filter::FAILED:
      console.error(item.display, error);
      return;
    }
  }

  const archive::Source &content =
      thinned ? *thinned : static_cast<const archive::Source &>(data);
  const Output::Outcome outcome = output.file(written, content, attributes);

  if (outcome == Output::HARDLINKED)
    console.progress(2, "hardlinked ./" + item.relative);
  else if (outcome == Output::COPIED)
    console.progress(2, std::to_string(content.size()) + " bytes for ./" +
                            item.relative);
}

void Walker::visitSpecial(const Item &item) {
  switch (item.info.special) {
  case platform::SPECIAL_FIFO:
    console.warning(item.display + ": skipped a FIFO");
    break;
  case platform::SPECIAL_SOCKET:
    console.error(item.display, "Operation not supported on socket");
    break;
  default:
    console.error(item.display, "Operation not supported on device");
    break;
  }
}

} // namespace copy
