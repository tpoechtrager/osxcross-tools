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

#include "common/formats/extract/segments.h"

#include <cstdio>

#include "common/formats/archive/cpio.h"
#include "test-framework/test.h"

namespace {

struct Item {
  std::string name;
  std::string data;
  unsigned mode;
  unsigned ino;
};

std::string makeCpio(const std::vector<Item> &items) {
  std::string out;

  for (size_t i = 0; i <= items.size(); ++i) {
    const Item item =
        i < items.size() ? items[i] : Item{"TRAILER!!!", "", 0, 0};
    char header[80];
    snprintf(header, sizeof(header),
             "070707%06o%06o%06o%06o%06o%06o%06o%011o%06o%011o", 0, item.ino,
             item.mode, 0, 0, 1, 0, 0,
             static_cast<unsigned>(item.name.size() + 1),
             static_cast<unsigned>(item.data.size()));
    out += header;
    out += item.name;
    out += '\0';
    out += item.data;
  }

  return out;
}

// "name:size:data" of each entry.
class Collector : public archive::CpioHandler {
public:
  Action entry(const archive::CpioEntry &e) override {
    text += e.name + ":" + std::to_string(e.size) + ":";
    return READ_DATA;
  }

  bool data(const archive::CpioEntry &, const uint8_t *bytes,
            size_t size) override {
    text.append(reinterpret_cast<const char *>(bytes), size);
    return true;
  }

  bool entryEnd(const archive::CpioEntry &) override {
    text += ";";
    return true;
  }

  std::string text;
};

// The entries with segments of four bytes joined.
std::string join(const std::vector<Item> &items) {
  const std::string archiveData = makeCpio(items);
  const unpack::CpioFeed feed = [&archiveData](archive::CpioHandler &handler,
                                               std::string &error) {
    archive::CpioReader reader(handler);
    reader.start(0);

    // A byte at a time, so that the data of an entry arrives in pieces.
    for (char c : archiveData) {
      const uint8_t byte = static_cast<uint8_t>(c);

      if (!reader.feed(&byte, 1, error))
        return false;
    }

    return true;
  };
  const unpack::CpioFeed joined = unpack::joinSegments(feed, 4);
  std::string error, first;

  // Each pass of an extraction gives the same.
  for (int pass = 0; pass < 2; ++pass) {
    Collector collector;
    REQUIRE(joined(collector, error));

    if (pass == 0)
      first = collector.text;
    else
      CHECK_EQ(collector.text, first);
  }

  return first;
}

const unsigned File = 0100644;

} // unnamed namespace

TEST("segments of a large file are one entry") {
  CHECK_EQ(join({{"./a", "1234", File, 1},
                 {"./a", "5678", File, 2},
                 {"./a", "90", File, 3},
                 {"./b", "bb", File, 4}}),
           "./a:10:1234567890;./b:2:bb;");
  // A file of exactly two segments, and two files of this kind.
  CHECK_EQ(join({{"./a", "1234", File, 1},
                 {"./a", "5678", File, 2},
                 {"./b", "abcd", File, 3},
                 {"./b", "e", File, 4}}),
           "./a:8:12345678;./b:5:abcde;");
}

TEST("repeated names that are no segments stay as they are") {
  // After a short segment, with another mode, the same inode, apart from
  // each other, a part larger than a segment and a symbolic link.
  CHECK_EQ(join({{"./a", "12", File, 1}, {"./a", "34", File, 2}}),
           "./a:2:12;./a:2:34;");
  CHECK_EQ(join({{"./a", "1234", File, 1}, {"./a", "5", 0100755, 2}}),
           "./a:4:1234;./a:1:5;");
  CHECK_EQ(join({{"./a", "1234", File, 1}, {"./a", "5", File, 1}}),
           "./a:4:1234;./a:1:5;");
  CHECK_EQ(join({{"./a", "1234", File, 1},
                 {"./b", "x", File, 2},
                 {"./a", "5", File, 3}}),
           "./a:4:1234;./b:1:x;./a:1:5;");
  CHECK_EQ(join({{"./a", "1234", File, 1}, {"./a", "56789", File, 2}}),
           "./a:4:1234;./a:5:56789;");
  CHECK_EQ(join({{"./a", "1234", File, 1}, {"./a", "b", 0120755, 2}}),
           "./a:4:1234;./a:1:b;");
}
