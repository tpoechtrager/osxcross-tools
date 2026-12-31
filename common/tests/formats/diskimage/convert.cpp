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

#include "common/formats/diskimage/convert.h"

#include <sys/stat.h>
#include <unistd.h>

#include <fstream>

#include "common/base/platform/platform.h"
#include "common/base/plist/plist.h"
#include "common/base/udif/trailer.h"
#include "common/base/util/file.h"
#include "common/tests/harness/image.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

// A raw disk "disk.raw" whose sectors differ, converted in place.
struct InPlace {
  InPlace() : dir(ut::tmpDir() + "/inplace"), path(dir + "/disk.raw") {
    ut::removeAll(dir);
    REQUIRE(ut::makeDirs(dir));

    for (size_t i = 0; i < 8192; ++i)
      disk += static_cast<char>(i * 7 + i / 512);

    REQUIRE(ut::writeFile(path, disk));
    request.source = request.image = path;
    request.overwrite = true;
    request.replaceSource = true;
    request.mode = diskimage::FORCED_RAW;
  }

  diskimage::ConvertResult run() {
    diskimage::ConvertNotes notes;
    return diskimage::convert(request, notes, error);
  }

  // The file, its mode and its names are those of before.
  void checkKept(const std::string &bytes, unsigned mode) {
    std::string found;
    REQUIRE(ut::readFile(path, found));
    CHECK(found == bytes);
    platform::FileInfo info;
    REQUIRE(platform::getFileInfo(path, false, info));
    CHECK_EQ(info.mode, mode);
    std::vector<std::string> names;
    REQUIRE(util::listDirectory(dir, names));

    for (const std::string &name : names)
      CHECK(name == "disk.raw" || name == "other");
  }

  // "other" is a second name of the file.
  void checkLinked() {
    platform::FileInfo first, second;
    REQUIRE(platform::getFileInfo(path, false, first));
    REQUIRE(platform::getFileInfo(dir + "/other", false, second));
    CHECK_EQ(first.file, second.file);
    CHECK_EQ(first.linkCount, 2u);
  }

  std::string dir, path, disk, error;
  diskimage::ConvertRequest request;
};

// The checksums of the whole image and of its tables, the only ones that
// this program writes.
void removeChecksums(std::string &image) {
  const uint8_t *trailer = reinterpret_cast<const uint8_t *>(image.data()) +
                           image.size() - udif::TrailerSize;
  const size_t offset = udif::getXmlOffset(trailer);
  const size_t length = udif::getXmlLength(trailer);
  plist::Value root;
  REQUIRE(plist::parse(image.substr(offset, length), root));
  plist::Value fork = root["resource-fork"];
  plist::Value tables = fork["blkx"];

  for (plist::Value &entry : tables.values) {
    plist::Value data = entry["Data"];
    data.string.replace(64, 4, 4, '\0'); // the type in the "mish" header
    entry.set("Data", data);
  }

  fork.set("blkx", tables);
  root.set("resource-fork", fork);
  const std::string xml = plist::writeXML(root);
  std::string tail = image.substr(image.size() - udif::TrailerSize);
  uint8_t *koly = reinterpret_cast<uint8_t *>(&tail[0]);
  udif::setXmlLength(koly, xml.size());
  tail.replace(udif::MasterChecksumField, 4, 4, '\0');
  image = image.substr(0, offset) + xml + tail;
}

} // unnamed namespace

TEST("a conversion replaces its source only under its one name") {
  InPlace test;
  REQUIRE(chmod(test.path.c_str(), 0600) == 0);
  test.request.replaceSource = false;
  CHECK_EQ(test.run(), diskimage::CONVERT_FAILED);
  CHECK_CONTAINS(test.error, "is the input");

  test.request.replaceSource = true;
  REQUIRE(link(test.path.c_str(), (test.dir + "/other").c_str()) == 0);
  CHECK_EQ(test.run(), diskimage::CONVERT_FAILED);
  CHECK_CONTAINS(test.error, "is the input");
  test.checkKept(test.disk, 0600);
  test.checkLinked();
  REQUIRE(unlink((test.dir + "/other").c_str()) == 0);

  const mode_t mask = umask(022);
  test.request.image = test.dir + "/./disk.raw";
  CHECK_EQ(test.run(), diskimage::CONVERTED);
  umask(mask);
  CHECK(harness::readDisk(test.path) == test.disk);
  platform::FileInfo info;
  REQUIRE(platform::getFileInfo(test.path, false, info));
  CHECK_EQ(info.mode, 0600u);
}

TEST("a source that gets another name is not replaced") {
  InPlace test;
  REQUIRE(chmod(test.path.c_str(), 0640) == 0);
  test.request.progress = [&test](uint64_t done, uint64_t total) {
    if (total != 0 && done == total)
      link(test.path.c_str(), (test.dir + "/other").c_str());
  };
  CHECK_EQ(test.run(), diskimage::CONVERT_FAILED);
  CHECK_CONTAINS(test.error, "changed while it was read");
  test.checkKept(test.disk, 0640);
  test.checkLinked();
}

// Reading the result back and writing it to the disk take long.
TEST("a source that changes before it is replaced is not replaced") {
  InPlace test;
  REQUIRE(chmod(test.path.c_str(), 0640) == 0);
  const std::string added(512, 'x');
  const std::string changed = test.disk + added;
  // The same file, with its mode.
  test.request.beforeLastCheck = [&] {
    std::ofstream file(test.path.c_str(), std::ios::app | std::ios::binary);
    file << added;
    REQUIRE(file.flush().good());
  };
  CHECK_EQ(test.run(), diskimage::CONVERT_FAILED);
  CHECK_CONTAINS(test.error, "changed while it was read");
  test.checkKept(changed, 0640);

  test.request.beforeLastCheck = [&test] {
    REQUIRE(link(test.path.c_str(), (test.dir + "/other").c_str()) == 0);
  };
  CHECK_EQ(test.run(), diskimage::CONVERT_FAILED);
  CHECK_CONTAINS(test.error, "changed while it was read");
  test.checkKept(changed, 0640);
  test.checkLinked();
}

// The result is read back by its name.
TEST("a umask does not keep a conversion in place from reading its result") {
  InPlace test;
  REQUIRE(chmod(test.path.c_str(), 0600) == 0);
  const mode_t mask = umask(0477);
  unsigned written = 0;
  test.request.beforeLastCheck = [&] {
    std::vector<std::string> names;
    REQUIRE(util::listDirectory(test.dir, names));

    for (const std::string &name : names) {
      platform::FileInfo info;

      if (name != "disk.raw" &&
          platform::getFileInfo(test.dir + "/" + name, false, info))
        written = info.mode;
    }
  };
  const diskimage::ConvertResult result = test.run();
  umask(mask);
  CHECK_EQ(result, diskimage::CONVERTED);
  CHECK_EQ(written, 0600u);
  platform::FileInfo info;
  REQUIRE(platform::getFileInfo(test.path, false, info));
  CHECK_EQ(info.mode, 0600u);
}

TEST("an image without checksums is not converted in place") {
  InPlace test;
  REQUIRE(test.run() == diskimage::CONVERTED);
  std::string image;
  REQUIRE(ut::readFile(test.path, image));
  removeChecksums(image);
  REQUIRE(ut::writeFile(test.path, image));
  REQUIRE(chmod(test.path.c_str(), 0644) == 0);
  test.request.mode = diskimage::AUTOMATIC;
  CHECK_EQ(test.run(), diskimage::CONVERT_FAILED);
  CHECK_CONTAINS(test.error, "checksum");
  test.checkKept(image, 0644);

  // To another file it is, with a note.
  test.request.image = test.dir + "/other";
  diskimage::ConvertNotes notes;
  CHECK_EQ(diskimage::convert(test.request, notes, test.error),
           diskimage::CONVERTED);
  CHECK(!notes.checksum.empty());
  CHECK(harness::readDisk(test.request.image) == test.disk);
}
