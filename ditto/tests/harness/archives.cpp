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

#include "harness/archives.h"

#include "common/formats/archive/file-source.h"
#include "common/formats/archive/zip-reader.h"
#include "test-framework/test.h"

namespace harness {

namespace {

struct Collector : archive::CpioHandler {
  Action entry(const archive::CpioEntry &entry) override {
    files.push_back(CpioFile{entry, std::string()});
    return READ_DATA;
  }

  bool data(const archive::CpioEntry &, const uint8_t *bytes,
            size_t size) override {
    files.back().data.append(reinterpret_cast<const char *>(bytes), size);
    return true;
  }

  std::vector<CpioFile> files;
};

struct Zip {
  explicit Zip(const std::string &path) {
    std::string error;
    REQUIRE(source.open(path, error));
    REQUIRE(reader.open(source, archive::ZipLimits(), error));
    CHECK(reader.gaps().empty());
  }

  std::string read(const archive::ZipEntry &entry) {
    compress::MemorySink sink;
    std::string error;
    REQUIRE(reader.read(entry, sink, error));
    return std::string(sink.bytes.begin(), sink.bytes.end());
  }

  archive::FileSource source;
  archive::ZipReader reader;
};

} // unnamed namespace

std::string zipNames(const std::string &path) {
  Zip zip(path);
  std::string names;

  for (const archive::ZipEntry &entry : zip.reader.entries()) {
    zip.read(entry);
    names += (names.empty() ? "" : " ") + entry.name;
  }

  return names;
}

std::string zipData(const std::string &path, const std::string &name) {
  Zip zip(path);

  for (const archive::ZipEntry &entry : zip.reader.entries()) {
    if (entry.name == name)
      return zip.read(entry);
  }

  FAIL("no entry " + name);
}

std::vector<CpioFile> cpioEntries(const std::string &bytes) {
  Collector collector;
  archive::CpioReader reader(collector);
  std::string error;
  REQUIRE(reader.feed(reinterpret_cast<const uint8_t *>(bytes.data()),
                      bytes.size(), error));
  CHECK(reader.finished());
  CHECK_EQ(bytes.size() % 512, 0u);
  return collector.files;
}

std::string cpioNames(const std::string &bytes) {
  std::string names;

  for (const CpioFile &file : cpioEntries(bytes))
    names += (names.empty() ? "" : " ") + file.entry.name;

  return names;
}

} // namespace harness
