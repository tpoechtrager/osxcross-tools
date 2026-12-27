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

#include "files/bom.h"

#include <algorithm>
#include <cerrno>

#include "common/base/platform/platform.h"
#include "common/base/util/file.h"
#include "common/formats/archive/file-source.h"
#include "common/formats/archive/pkg.h"
#include "common/formats/archive/xar-member.h"
#include "common/formats/archive/xar.h"

namespace files {

namespace {

class WriterSink : public compress::Sink {
public:
  explicit WriterSink(platform::FileWriter &writer) : writer(writer) {}

  bool write(const uint8_t *data, size_t size) override {
    return writer.write(data, size);
  }

private:
  platform::FileWriter &writer;
};

// A directory below /tmp with an unused name, mode 0700.
bool makeTemporaryDirectory(const std::string &name, std::string &path) {
  static const char Letters[] =
      "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";

  for (int attempt = 0; attempt < 100; ++attempt) {
    uint8_t random[6];

    if (!platform::getRandomBytes(random, sizeof(random)))
      return false;

    std::string suffix;

    for (uint8_t byte : random)
      suffix += Letters[byte % (sizeof(Letters) - 1)];

    path = "/tmp/" + name + ".boms." + suffix;

    if (platform::makeDirectory(path, 0700))
      return true;

    if (errno != EEXIST)
      return false;
  }

  return false;
}

// The directories of the member below 'target', which becomes the last of
// them.
bool makeDirectories(const std::string &member, std::string &target) {
  for (size_t start = 0;;) {
    const size_t end = member.find('/', start);

    if (end == std::string::npos)
      return true;

    target = util::joinPath(target, member.substr(start, end - start));

    if (!platform::makeDirectory(target, 0700) && errno != EEXIST)
      return false;

    start = end + 1;
  }
}

} // unnamed namespace

int extractBoms(const std::string &path, std::ostream &out,
                std::ostream &err) {
  const std::string failure = "Could not open package to extract Bom: " + path;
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

  std::string directory;
  std::vector<std::string> written;
  archive::MemberChecks checks;
  std::vector<const archive::XarFile *> members =
      archive::findComponentMembers(reader, "Bom");

  // The same output for each order of the table.
  std::sort(members.begin(), members.end(),
            [](const archive::XarFile *a, const archive::XarFile *b) {
              return a->path < b->path;
            });

  for (const archive::XarFile *member : members) {
    if (directory.empty() &&
        !makeTemporaryDirectory(util::getBaseName(path), directory)) {
      err << failure << "\n";
      return 1;
    }

    std::string target = directory;

    // A component inside a product may have no Bom beside it.
    if (!makeDirectories(member->path, target)) {
      err << failure << "\n";
      return 1;
    }

    target = util::joinPath(target, "Bom");
    platform::FileWriter writer;
    WriterSink sink(writer);

    if (!writer.create(target, 0666) ||
        !archive::readMember(reader, *member, sink, checks, error) ||
        !writer.close()) {
      err << failure << "\n";
      return 1;
    }

    written.push_back(target);
  }

  for (const std::string &target : written)
    out << target << "\n";

  return 0;
}

} // namespace files
