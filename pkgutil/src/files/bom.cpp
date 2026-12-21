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

#include <cerrno>

#include "common/base/platform/platform.h"
#include "common/base/util/file.h"
#include "common/formats/archive/file-source.h"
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

// The members called Bom, at the top level or directly in a directory with
// the name of a component.
bool isBom(const archive::XarFile &file) {
  if (file.type != "file" || !file.hasData)
    return false;

  const size_t slash = file.path.rfind('/');
  const std::string name =
      slash == std::string::npos ? file.path : file.path.substr(slash + 1);
  const std::string parent =
      slash == std::string::npos ? std::string() : file.path.substr(0, slash);
  return name == "Bom" &&
         (parent.empty() ||
          (parent.find('/') == std::string::npos && parent.size() > 4 &&
           parent.compare(parent.size() - 4, 4, ".pkg") == 0));
}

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

  for (const archive::XarFile &member : reader.files()) {
    if (!isBom(member))
      continue;

    if (directory.empty() &&
        !makeTemporaryDirectory(util::getBaseName(path), directory)) {
      err << failure << "\n";
      return 1;
    }

    const size_t slash = member.path.rfind('/');
    std::string target = directory;

    if (slash != std::string::npos) {
      target = util::joinPath(directory, member.path.substr(0, slash));

      if (!platform::makeDirectory(target, 0700) && errno != EEXIST) {
        err << failure << "\n";
        return 1;
      }
    }

    target = util::joinPath(target, "Bom");
    platform::FileWriter writer;
    WriterSink sink(writer);

    if (!writer.create(target, 0666) ||
        !archive::readMember(reader, member, sink, checks, error) ||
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
