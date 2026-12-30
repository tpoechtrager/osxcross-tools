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

#include <unistd.h>

#include "test-framework/files.h"
#include "test-framework/test.h"

TEST("a conversion replaces its source only under its one name") {
  const std::string dir = ut::tmpDir() + "/inplace";
  ut::removeAll(dir);
  REQUIRE(ut::makeDirs(dir));
  const std::string path = dir + "/disk.raw";
  REQUIRE(ut::writeFile(path, std::string(8192, 'd')));
  diskimage::ConvertRequest request;
  request.source = path;
  request.image = path;
  request.overwrite = true;
  request.mode = diskimage::FORCED_RAW;
  diskimage::ConvertNotes notes;
  std::string error;
  CHECK_EQ(diskimage::convert(request, notes, error),
           diskimage::CONVERT_FAILED);
  CHECK_CONTAINS(error, "is the input");

  request.replaceSource = true;
  REQUIRE(link(path.c_str(), (dir + "/other").c_str()) == 0);
  CHECK_EQ(diskimage::convert(request, notes, error),
           diskimage::CONVERT_FAILED);
  CHECK_CONTAINS(error, "is the input");
  REQUIRE(unlink((dir + "/other").c_str()) == 0);

  request.image = dir + "/./disk.raw";
  REQUIRE(diskimage::convert(request, notes, error) == diskimage::CONVERTED);
  std::string image;
  REQUIRE(ut::readFile(path, image));
  CHECK_CONTAINS(image, "koly");
}
