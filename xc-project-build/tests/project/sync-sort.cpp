/***********************************************************************
 *  OSXCross xc-project-build                                          *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see xc-project-build/COPYING.               *
 ***********************************************************************/


// The order of the children of a synchronized folder and the file types of
// their names (src/project/sync-folders.h). The lists are the orders that
// Xcode 26.6 wrote into the group tree for folders with these names.

#include <string>
#include <vector>

#include "project/sync-folders.h"
#include "test-framework/test.h"

namespace {

// Sort: files "<name>.c" in one folder.
// SortDirs: the same names as folders.
// Sort2: more names, with extensions.
// Sort3: names that differ in the extension or in leading zeros.
const char *const Sort[] = {
    " b.c", "_b.c", "-b.c", ",b.c", ";b.c", "!b.c", ".b.c", "'b.c", "(b.c",
    "@b.c", "#b.c", "+b.c", "~b.c", "😀.c", "1a.c", "9.c", "10.c", "a.c",
    "ä.c", "a b.c", "a_b.c", "a-b.c", "a,b.c", "a;b.c", "a!b.c", "a.b.c",
    "a'b.c", "a(b.c", "a@b.c", "a#b.c", "a+b.c", "a~b.c", "a1.c", "a01.c",
    "a001.c", "a1.5.c", "a1b.c", "a2.c", "a10.c", "Ba.c", "bb.c", "BC.c",
    "bD.c", "e.c", "é.c", "è.c", "ea.c", "ez.c", "f.c", "o.c", "ø.c", "oa.c",
    "oz.c", "ss.c", "z.c", "日本.c",
};

const char *const SortDirs[] = {
    " b", "_b", "-b", ",b", ";b", "!b", ".b", "'b", "(b", "@b", "#b", "+b",
    "~b", "😀", "1a", "9", "10", "a", "a.b", "ä", "a b", "a_b", "a-b", "a,b",
    "a;b", "a!b", "a'b", "a(b", "a@b", "a#b", "a+b", "a~b", "a1", "a1.5",
    "a01", "a001", "a1b", "a2", "a10", "Ba", "bb", "BC", "bD", "e", "é", "è",
    "ea", "ez", "f", "o", "ø", "oa", "oz", "ss", "z", "日本",
};

const char *const Sort2[] = {
    "1.5.c", "2.c", "02.c", "ab.c", "äb.c", "az.c", "cé.c", "éx.c", "ey.h",
    "ey", "ey.a", "ey.c", "ey.cpp", "ey-.c", "ey.y.c", "ey1.c", "sr.c", "ß.c",
    "st.c", "sz.c", "zz.a", "zz.b",
};

const char *const Sort3[] = {
    "p0x1.c", "p0x01.c", "p0x001.c", "p1x1.c", "p1x01.c", "p1x001.c",
    "p2x1.c", "p2x01.c", "p2x001.c", "p3x1.c", "p3x01.c", "p3x001.c",
    "p4x1.c", "p4x01.c", "p4x001.c", "p5x1.c", "p5x01.c", "p5x001.c",
    "p6x1.c", "p6x01.c", "p6x001.c", "p7x1.c", "p7x01.c", "p7x001.c",
    "p8x1.c", "p8x01.c", "p8x001.c", "p9x1.c", "p9x01.c", "p9x001.c", "s00.h",
    "s00.c", "s00.m", "s01.h", "s01.c", "s01.m", "s02.h", "s02.c", "s02.m",
    "s03.h", "s03.c", "s03.m", "s04.h", "s04.c", "s04.m", "s05.h", "s05.c",
    "s05.m", "s06.h", "s06.c", "s06.m", "s07.h", "s07.c", "s07.m", "s08.h",
    "s08.c", "s08.m", "s09.h", "s09.c", "s09.m", "s10.h", "s10.c", "s10.m",
    "s11.h", "s11.c", "s11.m", "s12.h", "s12.c", "s12.m", "s13.h", "s13.c",
    "s13.m", "s14.h", "s14.c", "s14.m", "s15.h", "s15.c", "s15.m", "s16.h",
    "s16.c", "s16.m", "s17.h", "s17.c", "s17.m", "s18.h", "s18.c", "s18.m",
    "s19.h", "s19.c", "s19.m", "s20.h", "s20.c", "s20.m", "s21.h", "s21.c",
    "s21.m", "s22.h", "s22.c", "s22.m", "s23.h", "s23.c", "s23.m",
};

std::string decompose(const std::string &name) {
  std::string text = name;
  const struct {
    const char *from;
    const char *to;
  } table[] = {
      {"\xC3\xA9", "e\xCC\x81"}, // U+00E9
      {"\xC3\xA8", "e\xCC\x80"}, // U+00E8
      {"\xC3\xA4", "a\xCC\x88"}, // U+00E4
  };

  for (const auto &entry : table) {
    for (size_t at = text.find(entry.from); at != std::string::npos;
         at = text.find(entry.from, at))
      text.replace(at, 2, entry.to), at += 3;
  }

  return text;
}

template <size_t count>
void checkOrder(const char *const (&names)[count], const char *label) {
  for (int form = 0; form < 4; ++form) {
    // The forms: NFC and NFC, NFD and NFD, NFC and NFD, NFD and NFC.
    ut::Context context(std::string(label) + " form " +
                        std::to_string(form));

    for (size_t i = 0; i < count; ++i) {
      for (size_t j = i + 1; j < count; ++j) {
        const std::string a =
            (form == 1 || form == 3) ? decompose(names[i]) : names[i];
        const std::string b =
            (form == 1 || form == 2) ? decompose(names[j]) : names[j];
        const int forward = project::compareSyncNames(a, b);
        const int backward = project::compareSyncNames(b, a);

        if (forward >= 0 || backward <= 0)
          FAIL("'" + std::string(names[i]) + "' must sort before '" +
               names[j] + "' (" + std::to_string(forward) + ", " +
               std::to_string(backward) + ")");
      }
    }
  }
}

} // unnamed namespace

TEST("files of one folder sort as measured") {
  checkOrder(Sort, "Sort");
}

TEST("folders sort as measured") {
  checkOrder(SortDirs, "SortDirs");
}

TEST("names with other extensions and numbers sort as measured") {
  checkOrder(Sort2, "Sort2");
}

TEST("ties of the base name sort as measured") {
  checkOrder(Sort3, "Sort3");
}

TEST("equal names compare equal") {
  CHECK_EQ(project::compareSyncNames("a.c", "a.c"), 0);
  CHECK_EQ(project::compareSyncNames("\xC3\xA9.c", "\xC3\xA9.c"), 0);
}

TEST("file types from the name") {
  const struct {
    const char *name;
    const char *type;
  } rows[] = {
      {"a.c", "sourcecode.c.c"},
      {"a.C", "sourcecode.cpp.cpp"},
      {"a.h", "sourcecode.c.h"},
      {"a.H", "sourcecode.cpp.h"},
      {"a.PNG", "image.png"},
      {"a.Plist", "text.plist"},
      {"a.SWIFT", "sourcecode.swift"},
      {"a.tar.gz", "archive.gzip"},
      {"Makefile", "sourcecode.make"},
      {"entry", "text"},
      {".gitignore", "text"},
      {"a.unknown", "text"},
      {"a.", "text"},
      {"P.xcassets", "folder.assetcatalog"},
      {"D.xcdatamodeld", "wrapper.xcdatamodeld"},
      {"x.docc", "folder.documentationcatalog"},
      {"x.entitlements", "text.plist.entitlements"},
  };

  for (const auto &row : rows)
    CHECK_EQ(project::getFileTypeByName(row.name), row.type);
}
