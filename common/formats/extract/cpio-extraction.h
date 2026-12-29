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

#ifndef OSXCROSS_COMMON_FORMATS_EXTRACT_CPIO_EXTRACTION_H
#define OSXCROSS_COMMON_FORMATS_EXTRACT_CPIO_EXTRACTION_H

// Writing a cpio archive with an Extractor, in two passes: scan() checks the
// names, the selection and the destinations and finds the hard links
// without writing, then write() writes. The extractor must have its root
// ready for scan() as in an extraction of a format that reads all entries
// first, and Extractor::startSecondPass() must be called between the two.
//
// The archive can be the whole tree, or the directory 'prefix' of a larger
// tree (the Payload or Scripts of an installer package): then the entries
// are written below that path, the entry "." of the archive is the
// directory itself, a directory is made up (mode 0755 and 'mtime') if there
// is none, and the package preflight of the extractor (conflicts, links, byte
// limits) runs in scan(). setPreflight() runs it for a whole tree too.
//
// Paths that are links of one file (the same device and inode, and more than
// one link) become hard links if they have no data of their own or the same
// data as the first one written. A link whose data differs is a file of its
// own. The shared file has the mode and the time of the entry that was
// written.
//
// The bytes of the archive come from a feed, which reads them again for each
// pass, so that every kind of stream (plain, gzip, pbzx, the Content of an
// .xip) can be used without this code knowing it.

#include <cstdint>
#include <functional>
#include <memory>
#include <string>

#include "common/base/util/text.h"
#include "common/formats/archive/cpio.h"
#include "common/formats/extract/extractor.h"
#include "common/formats/extract/names.h"

namespace unpack {

// The most hard-linked files that are remembered.
const size_t MaxCpioLinkGroups = 1000000;
// The longest symbolic link target that is read.
const size_t MaxCpioTargetSize = 65536;
// The data of a link that only stands for the first link of its file starts
// with this text, and the rest of it are zeros (cpio of Xcode .xip files).
const char CpioPlaceholder[] = "NULLcanary";
const size_t CpioPlaceholderSize = sizeof(CpioPlaceholder) - 1;

// The entry of the extractor for a cpio entry.
Entry cpioToEntry(const archive::CpioEntry &entry);

// The entries of a cpio archive that is a directory of a larger tree, for
// the inner handler: the names are prefixed with the path of the directory.
// The entry "." is the directory itself. If the archive has none, a
// directory entry is made up (mode 0755 and the time of the part) at the end.
class CpioPrefixHandler : public archive::CpioHandler {
public:
  CpioPrefixHandler(archive::CpioHandler &inner, const std::string &prefix,
                    uint64_t mtime, std::string &error)
      : inner(inner), prefix(prefix), mtime(mtime), error(error),
        hasRoot(false), stopped(false) {}

  Action entry(const archive::CpioEntry &e) override {
    std::vector<std::string> components;

    if (!unpack::splitName(e.name, components, error) ||
        (components.empty() && !e.isDirectory())) {
      if (error.empty())
        error = "the name is empty";

      error = "'" + util::escape(e.name) + "': " + error;
      return STOP;
    }

    const std::string name = unpack::joinName(components, components.size());
    const bool root = name.empty();
    hasRoot = hasRoot || root;
    mapped = e;
    mapped.name = root ? prefix : prefix + "/" + name;
    const Action action = inner.entry(mapped);
    stopped = action == STOP;
    return action;
  }

  bool data(const archive::CpioEntry &, const uint8_t *bytes,
            size_t size) override {
    return inner.data(mapped, bytes, size);
  }

  bool entryEnd(const archive::CpioEntry &) override {
    return inner.entryEnd(mapped);
  }

  // After the last entry: the directory of an archive without a root.
  void finish() {
    if (!hasRoot && !stopped)
      makeRoot();
  }

private:
  Action makeRoot() {
    archive::CpioEntry root;
    root.name = prefix;
    root.mode = 040755;
    root.nlink = 2;
    root.mtime = mtime;
    const Action action = inner.entry(root);

    if (action == STOP) {
      stopped = true;
      return STOP;
    }

    if (!inner.entryEnd(root)) {
      stopped = true;
      return STOP;
    }

    return action;
  }

  archive::CpioHandler &inner;
  std::string prefix;
  uint64_t mtime;
  std::string &error;
  bool hasRoot;
  bool stopped;
  archive::CpioEntry mapped;
};

// Reads the whole cpio archive and gives it to 'handler', or stops when the
// handler does. False, with a reason, if the stream cannot be read.
typedef std::function<bool(archive::CpioHandler &handler, std::string &error)>
    CpioFeed;

class CpioExtraction {
public:
  CpioExtraction(Extractor &extractor, const CpioFeed &feed,
                 const std::string &prefix, uint64_t mtime);
  ~CpioExtraction();

  CpioExtraction(const CpioExtraction &) = delete;
  CpioExtraction &operator=(const CpioExtraction &) = delete;

  // Runs the package preflight in scan() also without a prefix.
  void setPreflight();

  bool scan(std::string &error);
  bool write(std::string &error);

private:
  struct Impl;
  std::unique_ptr<Impl> impl;
};

} // namespace unpack

#endif // OSXCROSS_COMMON_FORMATS_EXTRACT_CPIO_EXTRACTION_H
