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
 *  exception for OpenSSL; see xc-sdk-gen/COPYING.                     *
 ***********************************************************************/

#include "extract/report.h"

#include <sstream>

#include "test-framework/test.h"

TEST("the reporter shows the lines of the level that was chosen") {
  const extract::Verbosity levels[] = {extract::QUIET, extract::NORMAL,
                                       extract::VERBOSE, extract::DEBUG};
  const char *const expected[] = {"", "a\n", "a\nb\n", "a\nb\nc\n"};

  for (int i = 0; i < 4; i++) {
    std::ostringstream out;
    extract::Reporter report(out, levels[i], false);
    report.line(extract::NORMAL, "a");
    report.line(extract::VERBOSE, "b");
    report.line(extract::DEBUG, "c");
    CHECK_EQ(out.str(), expected[i]);
  }
}

TEST("the progress line needs a terminal, and is cleared by the next line") {
  std::ostringstream plain;
  extract::Reporter none(plain, extract::NORMAL, false);
  none.progress("50%");
  none.endProgress();
  CHECK_EQ(plain.str(), "");

  std::ostringstream quiet;
  extract::Reporter silent(quiet, extract::QUIET, true);
  silent.progress("50%");
  CHECK_EQ(quiet.str(), "");

  std::ostringstream out;
  extract::Reporter report(out, extract::NORMAL, true);
  CHECK(report.hasProgressLine());
  report.progress("long line");
  // A shorter line is padded, so that no rest of the longer one stays.
  report.progress("short");
  report.line(extract::NORMAL, "text");
  CHECK_EQ(out.str(),
           "\rlong line"
           "\rshort    \rshort"
           "\r     \r"
           "text\n");

  // Nothing to clear after the line was cleared.
  std::ostringstream again;
  extract::Reporter second(again, extract::NORMAL, true);
  second.endProgress();
  CHECK_EQ(again.str(), "");
}

TEST("sizes and times are written in plain units") {
  CHECK_EQ(extract::formatBytes(0), "0 bytes");
  CHECK_EQ(extract::formatBytes(999), "999 bytes");
  CHECK_EQ(extract::formatBytes(1000), "1.00 kB");
  CHECK_EQ(extract::formatBytes(812000), "812 kB");
  CHECK_EQ(extract::formatBytes(74600000), "74.6 MB");
  CHECK_EQ(extract::formatBytes(2072504600ull), "2.07 GB");
  CHECK_EQ(extract::formatBytes(999999), "1.00 MB");
  CHECK_EQ(extract::formatBytes(12345678901234ull), "12.3 TB");

  CHECK_EQ(extract::formatSeconds(0.04), "0.0 s");
  CHECK_EQ(extract::formatSeconds(21.34), "21.3 s");
  CHECK_EQ(extract::formatSeconds(59.9), "59.9 s");
  CHECK_EQ(extract::formatSeconds(185.2), "3 min 5 s");

  CHECK_EQ(extract::baseName("a/b/Xcode.xip"), "Xcode.xip");
  CHECK_EQ(extract::baseName("C:\\dir\\Xcode.xip"), "Xcode.xip");
  CHECK_EQ(extract::baseName("Xcode.xip"), "Xcode.xip");
}
