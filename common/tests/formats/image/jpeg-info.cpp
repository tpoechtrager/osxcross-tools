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

// The files come from scripts/fixtures/jpeg.py.

#include "common/formats/image/jpeg-info.h"

#include <cstdio>
#include <string>

#include "common/tests/harness/fixtures.h"
#include "test-framework/test.h"

using namespace image;

namespace {

std::string describe(const JpegInfo &info) {
  char line[96];
  std::snprintf(line, sizeof(line), "%u %u %u %d %u %d %u ", info.width,
                info.height, unsigned(info.components), int(info.progressive),
                unsigned(info.orientation), info.adobeTransform,
                unsigned(info.trailing));
  std::string text = line;

  for (const uint8_t byte : info.icc) {
    std::snprintf(line, sizeof(line), "%02x", byte);
    text += line;
  }

  return text + "\n";
}

} // unnamed namespace

TEST("jpeg-info: the cases of the fixtures") {
  for (const harness::Case &entry : harness::loadCases("jpeg")) {
    JpegInfo info;
    std::string error;
    const bool ok = readJpegInfo(entry.input.data(), entry.input.size(), info,
                                 error);

    if (ok != entry.ok)
      FAIL(entry.name + ": " + (ok ? "was read" : error));

    if (entry.ok)
      CHECK_EQ(describe(info), std::string(entry.expected.begin(),
                                           entry.expected.end()));
    else if (error.find(entry.format) == std::string::npos)
      FAIL(entry.name + ": " + error);
  }
}
