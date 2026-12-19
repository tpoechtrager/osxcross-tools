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
 *  exception for OpenSSL; see xc-unpack/COPYING.                      *
 ***********************************************************************/

#include "listing/listing.h"

#include "test-framework/test.h"

TEST("escape writes control characters and backslashes in hexadecimal") {
  CHECK_EQ(listing::escape("plain name.txt"), std::string("plain name.txt"));
  CHECK_EQ(listing::escape("a\tb"), std::string("a\\x09b"));
  CHECK_EQ(listing::escape("a\nb\rc"), std::string("a\\x0ab\\x0dc"));
  CHECK_EQ(listing::escape("a\\b"), std::string("a\\\\b"));
  CHECK_EQ(listing::escape(std::string("a\0b", 3)), std::string("a\\x00b"));
  CHECK_EQ(listing::escape("\x7f"), std::string("\\x7f"));
  // Bytes of UTF-8 are not control characters.
  CHECK_EQ(listing::escape("caf\xc3\xa9"), std::string("caf\xc3\xa9"));
}

TEST("an entry is one line with the marker for what is missing") {
  std::string out, err;

  class Sink : public compress::Sink {
  public:
    explicit Sink(std::string &text) : text(text) {}
    bool write(const uint8_t *data, size_t size) override {
      text.append(reinterpret_cast<const char *>(data), size);
      return true;
    }
    std::string &text;
  } outSink(out), errSink(err);

  io::Output output(outSink, errSink);
  listing::Entry entry;
  entry.path = "a\tb";
  entry.type = listing::Entry::SYMLINK;
  entry.link = "t\n";
  CHECK(listing::writeEntry(output, entry, false, false));
  CHECK_EQ(out, std::string("a\\x09b\tsymlink\t-\t-\t-\t-\t-\tt\\x0a\n"));
  out.clear();
  CHECK(listing::writeEntry(output, entry, true, false));
  CHECK_EQ(out, std::string("a\tb\tsymlink\t-\t-\t-\t-\t-\tt\n\n"));
  out.clear();
  entry = listing::Entry();
  entry.path = "f";
  entry.hasMode = entry.hasUid = entry.hasGid = entry.hasMtime = true;
  entry.hasSize = true;
  entry.mode = 0100644;
  entry.uid = 7;
  entry.gid = 8;
  entry.mtime = -5;
  entry.size = 12;
  CHECK(listing::writeEntry(output, entry, false, true));
  CHECK_EQ(out, std::string("f\tfile\t644\t7\t8\t-5\t12\t-\t-\n"));
  out.clear();
  entry.hash = "abc";
  CHECK(listing::writeEntry(output, entry, false, true));
  CHECK_EQ(out, std::string("f\tfile\t644\t7\t8\t-5\t12\t-\tabc\n"));
}
