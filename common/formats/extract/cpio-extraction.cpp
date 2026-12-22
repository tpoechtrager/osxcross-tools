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

#include "common/formats/extract/cpio-extraction.h"

#include <set>
#include <utility>
#include <vector>

#include "common/base/util/text.h"
#include "common/formats/archive/cpio-links.h"
#include "common/formats/extract/names.h"

namespace unpack {

namespace {

// The data of a link that only stands for the first link of its file (see
// ExtractScanner).
const char PlaceholderText[] = "NULLcanary";
const size_t PlaceholderSize = sizeof(PlaceholderText) - 1;
const size_t MaxTargetSize = MaxCpioTargetSize;

// "x", first pass: checks all names and the selection, and notes the hard
// links. Nothing is written.
//
// In the cpio archives of an Xcode .xip only the first link of a file has the
// data. The other links have the size of the file, but their data is the
// bytes "NULLcanary" and zeros, which "cpio -i" of Apple replaces by a link.
// Such a link is noted as a link without data, so that it gets the data of
// the first one. The data of every other link is its own, as in other odc
// archives.
class ExtractScanner : public archive::CpioHandler {
public:
  ExtractScanner(unpack::Extractor &extractor, archive::CpioLinks &links,
                 bool package)
      : extractor(extractor), links(links), failed(false), probing(false),
        package(package), selected(false), probeOffset(0),
        probeMatches(true) {}

  Action entry(const archive::CpioEntry &e) override {
    selected = false;
    probing = false;
    failed = true;

    if (!extractor.scan(convert(e), selected, error))
      return STOP;

    // What exists in the target must not stop the extraction half way.
    if (selected && !extractor.checkDestination(convert(e), error))
      return STOP;

    if (selected && e.isSymlink() && e.size > MaxTargetSize) {
      error = "'" + util::escape(e.name) +
              "': the symbolic link target is too long";
      return STOP;
    }

    if (package) {
      if (selected && !extractor.planPath(convert(e), error))
        return STOP;

      if (selected && e.isSymlink()) {
        target.clear();
        failed = false;
        return READ_DATA;
      }

      if (e.isRegular() && e.nlink > 1 &&
          !extractor.planLink(e.name, error))
        return STOP;
    }

    // Is it a later link whose data is the placeholder?
    if (e.isRegular() && e.nlink > 1 && e.size >= PlaceholderSize &&
        !groups.insert(std::make_pair(e.dev, e.ino)).second) {
      probing = true;
      probeOffset = 0;
      probeMatches = true;
      failed = false;
      return READ_DATA;
    }

    if (!note(e))
      return STOP;

    failed = false;
    return SKIP_DATA;
  }

  bool data(const archive::CpioEntry &, const uint8_t *bytes,
            size_t size) override {
    if (!probing) {
      target.append(reinterpret_cast<const char *>(bytes), size);
      return true;
    }

    for (size_t i = 0; i < size && probeMatches; i++) {
      const uint64_t at = probeOffset + i;
      probeMatches = bytes[i] ==
                     (at < PlaceholderSize
                          ? static_cast<uint8_t>(PlaceholderText[at])
                          : 0);
    }

    probeOffset += size;
    return true;
  }

  bool entryEnd(const archive::CpioEntry &e) override {
    if (package && selected && e.isSymlink()) {
      unpack::Entry entry = convert(e);
      entry.link = target;
      failed = !extractor.planTarget(entry, error);
      return !failed;
    }

    if (!probing)
      return true;

    probing = false;
    archive::CpioEntry noted = e;

    if (probeMatches)
      noted.size = 0;

    failed = !note(noted);
    return !failed;
  }

  bool note(const archive::CpioEntry &e) {
    if (package && selected && e.isRegular() &&
        !extractor.planBytes(convert(e), 1, error))
      return false;

    return links.note(e, selected, error);
  }

  static unpack::Entry convert(const archive::CpioEntry &e) {
    return cpioToEntry(e);
  }

  unpack::Extractor &extractor;
  archive::CpioLinks &links;
  bool failed;
  std::string error;

private:
  bool probing;
  bool package;
  std::string target;
  bool selected;
  uint64_t probeOffset;
  bool probeMatches;
  // The (device, inode) of the files that have a link already.
  std::set<std::pair<uint64_t, uint64_t> > groups;
};

// "x", second pass: writes the entries. A link without data gets its data
// when the link that has it is read.
class ExtractWriter : public archive::CpioHandler {
public:
  ExtractWriter(unpack::Extractor &extractor, const archive::CpioLinks &links)
      : extractor(extractor), links(links), failed(false), inFile(false),
        isLink(false) {}

  Action entry(const archive::CpioEntry &e) override {
    current = ExtractScanner::convert(e);
    inFile = isLink = false;
    target.clear();
    bool selected = false;

    if (!extractor.scan(current, selected, error))
      return stop();

    if (e.isRegular()) {
      const archive::CpioLinkAction action = links.action(e, selected);

      if (action.defer || !action.readData)
        return SKIP_DATA;

      std::vector<unpack::Entry> copies;

      if (action.group != nullptr) {
        for (size_t i = 0; i < action.group->names.size(); i++) {
          unpack::Entry copy = current;
          copy.path = action.group->names[i];
          copy.mode = action.group->modes[i] & 07777;
          copy.mtime = static_cast<int64_t>(action.group->mtimes[i]);
          copy.size = action.group->size;
          copies.push_back(copy);
        }
      }

      if (!extractor.beginFile(current, action.writeHere, copies, error))
        return stop();

      inFile = true;
      return e.size > 0 ? READ_DATA : SKIP_DATA;
    }

    if (!selected)
      return SKIP_DATA;

    if (e.isDirectory()) {
      if (!extractor.makeDirectory(current, error))
        return stop();

      return SKIP_DATA;
    }

    if (e.isSymlink()) {
      isLink = true;
      return READ_DATA;
    }

    return SKIP_DATA;
  }

  bool data(const archive::CpioEntry &, const uint8_t *bytes,
            size_t size) override {
    if (isLink) {
      target.append(reinterpret_cast<const char *>(bytes), size);
      return true;
    }

    return extractor.write(bytes, size, error) || (failed = true, false);
  }

  bool entryEnd(const archive::CpioEntry &) override {
    if (inFile) {
      inFile = false;

      if (!extractor.endFile(error))
        return (failed = true, false);
    }

    if (isLink) {
      isLink = false;
      current.link = target;

      if (!extractor.makeSymlink(current, error))
        return (failed = true, false);
    }

    return true;
  }

  unpack::Extractor &extractor;
  const archive::CpioLinks &links;
  bool failed;
  std::string error;

private:
  Action stop() {
    failed = true;
    return STOP;
  }

  unpack::Entry current;
  bool inFile;
  bool isLink;
  std::string target;
};

} // unnamed namespace

struct CpioExtraction::Impl {
  Impl(Extractor &extractor, const CpioFeed &feed, const std::string &prefix,
       uint64_t mtime)
      : extractor(extractor), feed(feed), prefix(prefix), mtime(mtime),
        links(MaxCpioLinkGroups, MaxCpioLinkGroups) {}

  // Feeds the archive to the handler, below the prefix if there is one.
  bool run(archive::CpioHandler &handler, std::string &error) {
    if (prefix.empty())
      return feed(handler, error);

    std::string reason;
    CpioPrefixHandler prefixed(handler, prefix, mtime, reason);

    if (!feed(prefixed, error))
      return false;

    if (!reason.empty()) {
      error = reason;
      return false;
    }

    prefixed.finish();

    if (!reason.empty()) {
      error = reason;
      return false;
    }

    return true;
  }

  Extractor &extractor;
  CpioFeed feed;
  std::string prefix;
  uint64_t mtime;
  archive::CpioLinks links;
};

CpioExtraction::CpioExtraction(Extractor &extractor, const CpioFeed &feed,
                               const std::string &prefix, uint64_t mtime)
    : impl(new Impl(extractor, feed, prefix, mtime)) {}

CpioExtraction::~CpioExtraction() {}

bool CpioExtraction::scan(std::string &error) {
  const bool package = !impl->prefix.empty();
  ExtractScanner scanner(impl->extractor, impl->links, package);
  std::string reason;

  if (!impl->run(scanner, reason) || scanner.failed) {
    error = scanner.failed ? scanner.error : reason;
    return false;
  }

  if (!impl->links.finish(error))
    return false;

  if (package) {
    for (const archive::CpioLinkGroup &group : impl->links.groups()) {
      Entry copy;
      copy.path = group.names.front();
      copy.size = group.size;

      if (!impl->extractor.planBytes(copy, group.names.size(), error))
        return false;
    }
  }

  return true;
}

bool CpioExtraction::write(std::string &error) {
  ExtractWriter writer(impl->extractor, impl->links);
  std::string reason;

  if (!impl->run(writer, reason) || writer.failed) {
    error = writer.failed ? writer.error : reason;
    return false;
  }

  return true;
}

Entry cpioToEntry(const archive::CpioEntry &e) {
  Entry entry;
  entry.path = e.name;
  entry.hasMode = entry.hasMtime = true;
  entry.mode = e.mode & 07777;
  entry.mtime = static_cast<int64_t>(e.mtime);
  entry.size = e.size;

  switch (e.mode & 0170000) {
  case 0040000:
    entry.type = Entry::DIRECTORY;
    break;
  case 0100000:
    entry.type = Entry::FILE;
    break;
  case 0120000:
    entry.type = Entry::SYMLINK;
    break;
  default:
    entry.type = Entry::OTHER;
    entry.kind = (e.mode & 0170000) == 0010000   ? "a FIFO"
                 : (e.mode & 0170000) == 0020000 ? "a character device"
                 : (e.mode & 0170000) == 0060000 ? "a block device"
                 : (e.mode & 0170000) == 0140000 ? "a socket"
                                                 : "an entry of an "
                                                   "unknown type";
    break;
  }

  return entry;
}

} // namespace unpack
