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

#ifndef OSXCROSS_DITTO_ARCHIVE_ARCHIVE_OUTPUT_H
#define OSXCROSS_DITTO_ARCHIVE_ARCHIVE_OUTPUT_H

// Writes what a Walker reads as the entries of an archive, and the attributes
// as AppleDouble files: behind their file, those of a directory behind what
// is in it, or below __MACOSX. The attributes of the root of a source are not
// archived, as by Apple's ditto.

#include <functional>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "common/formats/archive/cpio-writer.h"
#include "common/formats/archive/zip-writer.h"
#include "copy/walker.h"

namespace archive {

class ArchiveOutput : public copy::Output {
public:
  // 'prefix' is what --keepParent puts in front of the names: empty, or a
  // directory with its '/'.
  ArchiveOutput(program::Console &console, const std::string &prefix,
                bool sequester)
      : console(console), prefix(prefix), sequester(sequester),
        broken(false) {}

  bool enterDirectory(const copy::Item &item,
                      const copy::Attributes &attributes) override;
  void leaveDirectory(const copy::Item &item) override;
  Outcome file(const copy::Item &item, const Source &data,
               const copy::Attributes &attributes) override;
  bool symlink(const copy::Item &item) override;

  // 'isArchived' says whether the source has an entry of this name, below its
  // root. An AppleDouble file of that name is then left out.
  void setSourceNames(std::function<bool(const std::string &)> isArchived) {
    this->isArchived = isArchived;
  }

  // Writes the end of the archive.
  virtual bool finish(std::string &error) = 0;

  // Whether the archive cannot be written any further.
  bool isBroken() const { return broken; }

protected:
  // 'name' is relative and empty for the root, which only CPIO has.
  virtual bool addDirectory(const std::string &name,
                            const platform::TreeEntry &info, unsigned mode,
                            std::string &error) = 0;
  virtual bool addFile(const std::string &name,
                       const platform::TreeEntry &info, unsigned mode,
                       unsigned linkCount, const Source &data,
                       std::string &error) = 0;
  virtual bool addSymlink(const std::string &name,
                          const platform::TreeEntry &info,
                          std::string &error) = 0;

  program::Console &console;

private:
  bool check(bool good, const std::string &error);
  std::string nameOf(const copy::Item &item) const;
  void addAttributes(const copy::Item &item,
                     const copy::Attributes &attributes);
  // Below __MACOSX, the directories above 'name'.
  bool addParents(const std::string &name, const platform::TreeEntry &info);

  const std::string prefix;
  const bool sequester;
  bool broken;
  // The attributes of the directories that are open.
  std::vector<copy::Attributes> open;
  std::set<std::string> directories;
  std::function<bool(const std::string &)> isArchived;
};

class CpioOutput : public ArchiveOutput {
public:
  CpioOutput(program::Console &console, const std::string &prefix,
             compress::Sink &sink)
      : ArchiveOutput(console, prefix, false), writer(sink), next(0) {}

  // The entry "." with the metadata of 'info', for a source that is a file.
  bool addRoot(const platform::TreeEntry &info, std::string &error) {
    return addDirectory("", info, info.mode, error);
  }

  bool finish(std::string &error) override { return writer.finish(error); }

protected:
  bool addDirectory(const std::string &name, const platform::TreeEntry &info,
                    unsigned mode, std::string &error) override;
  bool addFile(const std::string &name, const platform::TreeEntry &info,
               unsigned mode, unsigned linkCount, const Source &data,
               std::string &error) override;
  bool addSymlink(const std::string &name, const platform::TreeEntry &info,
                  std::string &error) override;

private:
  CpioEntry makeEntry(const std::string &name,
                      const platform::TreeEntry &info, uint32_t mode) const;

  CpioWriter writer;
  uint64_t next; // inode
  // Of the files with several names.
  std::map<std::pair<uint64_t, uint64_t>, uint64_t> inodes;
};

class ZipOutput : public ArchiveOutput {
public:
  ZipOutput(program::Console &console, const std::string &prefix,
            bool sequester, compress::Sink &sink, const ZipOptions &options)
      : ArchiveOutput(console, prefix, sequester), writer(sink, options),
        count(0) {}

  bool finish(std::string &error) override { return writer.finish(error); }

  bool isEmpty() const { return count == 0; }

protected:
  bool addDirectory(const std::string &name, const platform::TreeEntry &info,
                    unsigned mode, std::string &error) override;
  bool addFile(const std::string &name, const platform::TreeEntry &info,
               unsigned mode, unsigned linkCount, const Source &data,
               std::string &error) override;
  bool addSymlink(const std::string &name, const platform::TreeEntry &info,
                  std::string &error) override;

private:
  ZipWriter writer;
  size_t count;
};

} // namespace archive

#endif // OSXCROSS_DITTO_ARCHIVE_ARCHIVE_OUTPUT_H
