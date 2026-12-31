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

// What an image may replace: only what was at its path when it was begun.

#include <unistd.h>

#include <functional>

#include "common/base/platform/platform.h"
#include "common/base/util/file.h"
#include "common/formats/diskimage/convert.h"
#include "common/formats/diskimage/create.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

// Makes 'out' from a raw disk or of nothing; 'change' runs while it is
// written.
bool make(const std::string &dir, bool convert, bool overwrite,
          const std::function<void()> &change, std::string &error) {
  bool changed = false;
  const diskimage::Progress progress = [&](uint64_t done, uint64_t total) {
    if (!changed && total != 0 && done == total) {
      changed = true;
      change();
    }
  };

  if (!convert) {
    diskimage::CreateRequest request;
    request.image = dir + "/out";
    request.overwrite = overwrite;
    request.volumeName = "v";
    request.sectors = 2048;
    request.progress = progress;
    return diskimage::create(request, error);
  }

  REQUIRE(ut::writeFile(dir + "/source", std::string(8192, 'd')));
  diskimage::ConvertRequest request;
  request.source = dir + "/source";
  request.image = dir + "/out";
  request.overwrite = overwrite;
  request.mode = diskimage::FORCED_RAW;
  request.progress = progress;
  diskimage::ConvertNotes notes;
  return diskimage::convert(request, notes, error) == diskimage::CONVERTED;
}

std::string read(const std::string &path) {
  std::string content;
  REQUIRE(ut::readFile(path, content));
  return content;
}

} // unnamed namespace

TEST("an image replaces only what was at its path when it was begun") {
  for (const bool convert : {false, true}) {
    for (const bool overwrite : {false, true}) {
      ut::Context context(std::string(convert ? "convert" : "create") +
                          (overwrite ? " -ov" : ""));
      const std::string dir = ut::tmpDir() + "/replace";
      ut::removeAll(dir);
      REQUIRE(ut::makeDirs(dir));
      const std::string out = dir + "/out";
      std::string error;

      // A file that appears.
      CHECK(!make(
          dir, convert, overwrite, [&] { REQUIRE(ut::writeFile(out, "new")); },
          error));
      CHECK_CONTAINS(error, "exists");
      CHECK_EQ(read(out), "new");

      if (!overwrite)
        continue;

      // Another file at the place of the one that was there.
      REQUIRE(ut::writeFile(dir + "/other", "other"));
      CHECK(!make(
          dir, convert, overwrite,
          [&] { REQUIRE(rename((dir + "/other").c_str(), out.c_str()) == 0); },
          error));
      CHECK_CONTAINS(error, "is not the file that is replaced");
      CHECK_EQ(read(out), "other");

      // The one that was there, and a link, whose target stays.
      CHECK(make(dir, convert, overwrite, [] {}, error));
      REQUIRE(unlink(out.c_str()) == 0);
      REQUIRE(ut::writeFile(dir + "/target", "target"));
      REQUIRE(ut::makeSymlink("target", out));
      CHECK(make(dir, convert, overwrite, [] {}, error));
      CHECK_EQ(read(dir + "/target"), "target");
      platform::FileInfo info;
      REQUIRE(platform::getFileInfo(out, false, info));
      CHECK_EQ(info.type, platform::FILE_REGULAR);
    }
  }
}
