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

#include <map>
#include <set>
#include <utility>
#include <vector>

#include "common/base/util/text.h"
#include "common/formats/archive/cpio-links.h"
#include "common/formats/extract/names.h"

namespace unpack {

namespace {

const size_t MaxTargetSize = MaxCpioTargetSize;

// 64-bit FNV-1a, to tell in the package preflight whether links of a file
// store the same data. A collision only makes the byte count too small: the
// writing compares the data itself and counts again.
const uint64_t FnvOffset = 14695981039346656037ull;
const uint64_t FnvPrime = 1099511628211ull;

// "x", first pass: checks all names and the selection, and notes the hard
// links. Nothing is written.
//
// In the cpio archives of an Xcode .xip only the first link of a file has the
// data. The other links have the size of the file, but their data is the
// bytes "NULLcanary" and zeros, and "xip --expand" of Apple makes them links.
// Such a link is noted as a link without data, so that it gets the data of
// the first one. The data of every other link is its own, as in other odc
// archives.
class ExtractScanner : public archive::CpioHandler {
public:
  ExtractScanner(unpack::Extractor &extractor, archive::CpioLinks &links,
                 bool package)
      : extractor(extractor), links(links), failed(false), probing(false),
        package(package), hashing(false), hash(0), selected(false),
        probeOffset(0), probeMatches(true) {}

  Action entry(const archive::CpioEntry &e) override {
    selected = false;
    probing = false;
    hashing = false;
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
    }

    if (e.isRegular() && e.nlink > 1 && !extractor.planLink(e.name, error))
      return STOP;

    // Is it a later link whose data is the placeholder?
    if (e.isRegular() && e.nlink > 1 && e.size >= CpioPlaceholderSize &&
        !groups.insert(std::make_pair(e.dev, e.ino)).second) {
      probing = true;
      probeOffset = 0;
      probeMatches = true;
    }

    hashing = package && selected && e.isRegular() && e.nlink > 1;
    hash = FnvOffset;

    if (probing || hashing) {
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
    if (!probing && !hashing) {
      target.append(reinterpret_cast<const char *>(bytes), size);
      return true;
    }

    if (hashing) {
      for (size_t i = 0; i < size; i++)
        hash = (hash ^ bytes[i]) * FnvPrime;
    }

    if (!probing)
      return true;

    for (size_t i = 0; i < size && probeMatches; i++) {
      const uint64_t at = probeOffset + i;
      probeMatches = bytes[i] ==
                     (at < CpioPlaceholderSize
                          ? static_cast<uint8_t>(CpioPlaceholder[at])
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

    if (!probing && !hashing)
      return true;

    archive::CpioEntry noted = e;

    if (probing && probeMatches)
      noted.size = 0;

    probing = false;
    failed = !note(noted);
    return !failed;
  }

  bool note(const archive::CpioEntry &e) {
    if (package && selected && e.isRegular() && !count(e))
      return false;

    return links.note(e, selected, error);
  }

  // Counts the bytes of a selected file of a package: those of a link that
  // will be a hard link to the first file of its group count once.
  bool count(const archive::CpioEntry &e) {
    const unpack::Entry entry = convert(e);

    if (e.nlink > 1 && e.size > 0) {
      const bool linkable = extractor.canLink(entry);
      carriers[e.headerOffset] = linkable;
      const First first = {e.size, hash, linkable};
      const auto found =
          firsts.insert(std::make_pair(std::make_pair(e.dev, e.ino), first));

      if (!found.second && found.first->second.linkable &&
          found.first->second.size == e.size &&
          found.first->second.hash == hash)
        return true;
    }

    return extractor.planBytes(entry, 1, error);
  }

  // The bytes that the links without data of 'group' add to those of count().
  bool countGroup(const archive::CpioLinkGroup &group) {
    unpack::Entry entry;
    entry.path = group.names.front();
    entry.size = group.size;
    const auto carrier = carriers.find(group.carrier);
    uint64_t copies = group.names.size();

    if (carrier != carriers.end()) {
      if (carrier->second)
        copies = 0;
    } else {
      // The first link gets the data.
      unpack::Entry first = entry;
      first.hasMode = true;
      first.mode = group.modes.front() & 07777;

      if (extractor.canLink(first))
        copies = 1;
    }

    return extractor.planBytes(entry, copies, error);
  }

  static unpack::Entry convert(const archive::CpioEntry &e) {
    return cpioToEntry(e);
  }

  unpack::Extractor &extractor;
  archive::CpioLinks &links;
  bool failed;
  std::string error;

private:
  // The first selected link with data of a file in a package.
  struct First {
    uint64_t size;
    uint64_t hash;
    bool linkable;
  };

  bool probing;
  bool package;
  bool hashing;
  uint64_t hash;
  std::string target;
  bool selected;
  uint64_t probeOffset;
  bool probeMatches;
  // The (device, inode) of the files that have a link already.
  std::set<std::pair<uint64_t, uint64_t> > groups;
  std::map<std::pair<uint64_t, uint64_t>, First> firsts;
  // The selected links with data of a package by header offset, and whether
  // other paths can be links to them.
  std::map<uint64_t, bool> carriers;
};

// "x", second pass: writes the entries. A link without data gets its data
// when the link that has it is read, as a hard link to the file written then.
// A link with data of its own is compared with that file (beginSameFile()).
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

      std::vector<unpack::Entry> others;

      if (action.group != nullptr) {
        for (size_t i = 0; i < action.group->names.size(); i++) {
          unpack::Entry other = current;
          other.path = action.group->names[i];
          other.mode = action.group->modes[i] & 07777;
          other.mtime = static_cast<int64_t>(action.group->mtimes[i]);
          other.size = action.group->size;
          others.push_back(other);
        }
      }

      if (!beginFile(e, action.writeHere, others))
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

  // Starts the file of 'e', which is current, or the first of 'others'.
  bool beginFile(const archive::CpioEntry &e, bool writeHere,
                 const std::vector<unpack::Entry> &others) {
    if (e.nlink < 2)
      return extractor.beginFile(current, writeHere, others, error);

    const std::pair<uint64_t, uint64_t> key(e.dev, e.ino);
    const auto first = written.find(key);

    if (first != written.end() && others.empty())
      return extractor.beginSameFile(first->second, current, error);

    if (first == written.end()) {
      if (!extractor.planLink(e.name, error))
        return false;

      written[key] = writeHere || others.empty() ? current : others.front();
    }

    return extractor.beginFile(current, writeHere, others, error);
  }

  // The first file that was written for each file with several links.
  std::map<std::pair<uint64_t, uint64_t>, unpack::Entry> written;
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
        preflight(!prefix.empty()),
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
  bool preflight;
  archive::CpioLinks links;
};

CpioExtraction::CpioExtraction(Extractor &extractor, const CpioFeed &feed,
                               const std::string &prefix, uint64_t mtime)
    : impl(new Impl(extractor, feed, prefix, mtime)) {}

CpioExtraction::~CpioExtraction() {}

void CpioExtraction::setPreflight() { impl->preflight = true; }

bool CpioExtraction::scan(std::string &error) {
  ExtractScanner scanner(impl->extractor, impl->links,
                         impl->preflight);
  std::string reason;

  if (!impl->run(scanner, reason) || scanner.failed) {
    error = scanner.failed ? scanner.error : reason;
    return false;
  }

  if (!impl->links.finish(error))
    return false;

  if (impl->preflight) {
    for (const archive::CpioLinkGroup &group : impl->links.groups()) {
      if (!scanner.countGroup(group)) {
        error = scanner.error;
        return false;
      }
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
