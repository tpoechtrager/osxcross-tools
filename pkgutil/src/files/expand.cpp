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
 *  exception for OpenSSL; see pkgutil/COPYING.                        *
 ***********************************************************************/

#include "files/expand.h"

#include <cerrno>
#include <memory>

#include "common/base/platform/directory.h"
#include "common/base/platform/platform.h"
#include "common/base/util/text.h"
#include "common/formats/archive/cpio.h"
#include "common/formats/archive/file-source.h"
#include "common/formats/archive/pkg.h"
#include "common/formats/archive/xar-member.h"
#include "common/formats/archive/xar.h"
#include "common/formats/extract/extractor.h"
#include "common/formats/extract/names.h"

namespace files {

namespace {

// Writes the entries of a cpio archive below 'prefix' with the extractor.
class PartWriter : public archive::CpioHandler {
public:
  PartWriter(unpack::Extractor &extractor, const std::string &prefix)
      : hasRoot(false), inFile(false), failed(false), extractor(extractor),
        prefix(prefix) {}

  Action entry(const archive::CpioEntry &entry) override {
    current = unpack::Entry();
    current.hasMode = true;
    current.mode = entry.mode & 07777;
    current.hasMtime = true;
    current.mtime = static_cast<int64_t>(entry.mtime);
    current.size = entry.size;
    target.clear();
    std::string name = entry.name;

    while (name.compare(0, 2, "./") == 0)
      name.erase(0, 2);

    const bool root = name == "." || name.empty();
    current.path = root ? prefix : prefix + "/" + name;

    if (entry.isDirectory()) {
      current.type = unpack::Entry::DIRECTORY;
      hasRoot = hasRoot || root;
    } else if (entry.isRegular()) {
      current.type = unpack::Entry::FILE;
    } else if (entry.isSymlink()) {
      current.type = unpack::Entry::SYMLINK;
    } else {
      current.type = unpack::Entry::OTHER;
      current.kind = "a special file";
    }

    bool selected = false;

    if (!extractor.scan(current, selected, error))
      return fail();

    if (current.type == unpack::Entry::DIRECTORY) {
      if (!extractor.makeDirectory(current, error))
        return fail();

      return SKIP_DATA;
    }

    if (current.type == unpack::Entry::FILE) {
      if (!extractor.beginFile(current, true, std::vector<unpack::Entry>(),
                               error))
        return fail();

      inFile = true;
    }

    return READ_DATA;
  }

  bool data(const archive::CpioEntry &, const uint8_t *bytes,
            size_t size) override {
    if (current.type == unpack::Entry::SYMLINK) {
      target.append(reinterpret_cast<const char *>(bytes), size);
      return true;
    }

    return extractor.write(bytes, size, error);
  }

  bool entryEnd(const archive::CpioEntry &) override {
    if (current.type == unpack::Entry::FILE && inFile) {
      inFile = false;
      return extractor.endFile(error);
    }

    if (current.type == unpack::Entry::SYMLINK) {
      current.link = target;
      return extractor.makeSymlink(current, error);
    }

    return true;
  }

  bool hasRoot;
  bool inFile;
  bool failed;
  std::string error;

private:
  Action fail() {
    failed = true;
    return STOP;
  }

  unpack::Extractor &extractor;
  std::string prefix;
  unpack::Entry current;
  std::string target;
};

class ExtractSink : public compress::Sink {
public:
  explicit ExtractSink(unpack::Extractor &extractor) : extractor(extractor) {}

  bool write(const uint8_t *data, size_t size) override {
    return extractor.write(data, size, error);
  }

  std::string error;

private:
  unpack::Extractor &extractor;
};

bool isPart(const archive::XarFile &file, bool full,
            const std::vector<const archive::XarFile *> &scripts,
            const std::vector<const archive::XarFile *> &payloads) {
  for (const archive::XarFile *candidate : scripts) {
    if (candidate == &file)
      return true;
  }

  if (full) {
    for (const archive::XarFile *candidate : payloads) {
      if (candidate == &file)
        return true;
    }
  }

  return false;
}

} // unnamed namespace

int expandPackage(const std::string &path, const std::string &directory,
                  bool full, std::ostream &, std::ostream &err) {
  const std::string failure =
      "Could not open package for expansion: " + path;
  archive::FileSource source;
  archive::XarReader reader;
  std::string error;
  platform::FileInfo info;
  const std::string file = platform::normalizePath(path);

  if (!platform::getFileInfo(file, true, info) ||
      info.type != platform::FILE_REGULAR || !source.open(file, error) ||
      !reader.open(source, error)) {
    err << failure << "\n";
    return 1;
  }

  const std::string target = platform::normalizePath(directory);

  if (platform::getFileInfo(target, false, info)) {
    if (full)
      err << "Could not unarchive " << path << " (The operation couldn\xe2\x80"
          << "\x99t be completed. File exists)\n";
    else
      err << "Error encountered while creating " << directory
          << ". Error 17: File exists\n";

    return 1;
  }

  if (!platform::makeDirectory(target, 0777)) {
    err << "Error encountered while creating " << directory << ". Error "
        << errno << ": " << platform::getErrorMessage(errno) << "\n";
    return 1;
  }

  platform::Directory root;

  if (!root.openRoot(target)) {
    err << "Error encountered while creating " << directory << ". Error "
        << errno << ": " << platform::getErrorMessage(errno) << "\n";
    return 1;
  }

  unpack::Extractor extractor(root, unpack::Limits(),
                              std::vector<std::string>());

  if (!extractor.rootReady(error)) {
    err << "pkgutil: " << error << "\n";
    return 1;
  }

  const std::vector<const archive::XarFile *> scripts =
      archive::findComponentMembers(reader, "Scripts");
  const std::vector<const archive::XarFile *> payloads =
      archive::findPayloads(reader);
  archive::MemberChecks checks;
  std::vector<unpack::Entry> pending;

  for (const archive::XarFile &member : reader.files()) {
    if (member.hasData && isPart(member, full, scripts, payloads) &&
        member.encoding == archive::XarFile::STORED &&
        archive::probePayload(archive::SliceSource(
            source, reader.heapOffset() + member.offset, member.length)) !=
            archive::PAYLOAD_UNKNOWN) {
      if (!archive::checkMember(reader, source, member, checks, error)) {
        err << "pkgutil: " << error << "\n";
        return 1;
      }

      PartWriter writer(extractor, member.path);

      if (!archive::readPayload(reader, member, writer, error) ||
          writer.failed) {
        err << "pkgutil: " << (writer.failed ? writer.error : error) << "\n";
        return 1;
      }

      if (!writer.hasRoot) {
        unpack::Entry dir;
        dir.path = member.path;
        dir.type = unpack::Entry::DIRECTORY;
        dir.hasMode = true;
        dir.mode = 0755;

        if (!extractor.makeDirectory(dir, error)) {
          err << "pkgutil: " << error << "\n";
          return 1;
        }
      }

      continue;
    }

    unpack::Entry entry;
    entry.path = member.path;
    entry.hasMode = member.hasMode;
    entry.mode = member.mode;
    entry.hasMtime = member.hasMtime;
    entry.mtime = member.mtime;
    const archive::XarFile *holder = nullptr;

    if (member.type == "directory") {
      entry.type = unpack::Entry::DIRECTORY;
    } else if (member.type == "symlink") {
      entry.type = unpack::Entry::SYMLINK;
      entry.link = member.linkTarget;
    } else if (member.type == "file" || member.type == "hardlink") {
      entry.type = unpack::Entry::FILE;
      holder = archive::findStrictLinkData(reader, member, error);

      if (holder == nullptr) {
        err << "pkgutil: " << error << "\n";
        return 1;
      }

      entry.size = holder->hasData ? holder->size : 0;
    } else {
      entry.type = unpack::Entry::OTHER;
      entry.kind = "an entry of the type '" + member.type + "'";
    }

    bool selected = false;
    bool ok = extractor.scan(entry, selected, error);

    if (ok && entry.type == unpack::Entry::DIRECTORY)
      ok = extractor.makeDirectory(entry, error);
    else if (ok && entry.type == unpack::Entry::SYMLINK)
      ok = extractor.makeSymlink(entry, error);
    else if (ok && entry.type == unpack::Entry::FILE) {
      ok = extractor.beginFile(entry, true, std::vector<unpack::Entry>(),
                               error);

      if (ok && holder->hasData) {
        ExtractSink sink(extractor);
        ok = archive::readMember(reader, *holder, sink, checks, error);

        if (!ok && !sink.error.empty())
          error = sink.error;
      }

      ok = ok && extractor.endFile(error);
    }

    if (!ok) {
      err << "pkgutil: " << error << "\n";
      return 1;
    }
  }

  if (!extractor.finish(error)) {
    err << "pkgutil: " << error << "\n";
    return 1;
  }

  return 0;
}

} // namespace files
