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

#include "common/base/util/format.h"

#include <clocale>
#include <cstring>

#include "test-framework/test.h"

TEST("formatBytes writes units of 1000 with three digits") {
  CHECK_EQ(util::formatBytes(0), "0 bytes");
  CHECK_EQ(util::formatBytes(999), "999 bytes");
  CHECK_EQ(util::formatBytes(1000), "1.00 kB");
  CHECK_EQ(util::formatBytes(812000), "812 kB");
  CHECK_EQ(util::formatBytes(74600000), "74.6 MB");
  CHECK_EQ(util::formatBytes(2072504600ull), "2.07 GB");
  CHECK_EQ(util::formatBytes(999999), "1.00 MB");
  CHECK_EQ(util::formatBytes(12345678901234ull), "12.3 TB");
}

TEST("formatBinaryBytes writes units of 1024") {
  CHECK_EQ(util::formatBinaryBytes(24u << 20), "24 MiB");
  CHECK_EQ(util::formatBinaryBytes(1u << 20), "1 MiB");
  CHECK_EQ(util::formatBinaryBytes(1572864), "1.5 MiB");
  CHECK_EQ(util::formatBinaryBytes(786432), "768 KiB");
  CHECK_EQ(util::formatBinaryBytes(1024), "1 KiB");
  CHECK_EQ(util::formatBinaryBytes(1000), "1000 bytes");
  CHECK_EQ(util::formatBinaryBytes(0), "0 bytes");
}

TEST("formatSeconds switches to minutes at 60 seconds") {
  CHECK_EQ(util::formatSeconds(0.04), "0.0 s");
  CHECK_EQ(util::formatSeconds(21.34), "21.3 s");
  CHECK_EQ(util::formatSeconds(59.9), "59.9 s");
  CHECK_EQ(util::formatSeconds(185.2), "3 min 5 s");
}

TEST("plural uses the singular only for one") {
  CHECK_EQ(util::plural(0, "chunk", "chunks"), "0 chunks");
  CHECK_EQ(util::plural(1, "chunk", "chunks"), "1 chunk");
  CHECK_EQ(util::plural(2, "chunk", "chunks"), "2 chunks");
  CHECK_EQ(util::plural(1000000, "SDK", "SDKs"), "1000000 SDKs");
}

TEST("the decimal separator does not depend on the locale") {
  // A locale whose decimal separator is ','; the test is skipped on a system
  // that has none of these installed.
  static const char *const Locales[] = {
      "de_DE.UTF-8", "de_DE.utf8", "de_DE", "fr_FR.UTF-8", "fr_FR.utf8",
      "fr_FR",       "nl_NL.UTF-8", "nl_NL.utf8", "it_IT.UTF-8", "it_IT.utf8"};
  bool found = false;

  for (const char *name : Locales) {
    if (setlocale(LC_NUMERIC, name) && localeconv()->decimal_point[0] == ',') {
      found = true;
      break;
    }
  }

  if (!found)
    SKIP("no locale with ',' as the decimal separator is installed");

  CHECK_EQ(util::formatBytes(74600000), "74.6 MB");
  CHECK_EQ(util::formatBytes(1000), "1.00 kB");
  CHECK_EQ(util::formatBinaryBytes(1572864), "1.5 MiB");
  CHECK_EQ(util::formatSeconds(21.34), "21.3 s");
  setlocale(LC_NUMERIC, "C");
}
