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

#include "common/formats/archive/cpio-writer.h"

#include <cstring>
#include <vector>

#include "test-framework/test.h"

namespace {

struct Collector : archive::CpioHandler {
  Action entry(const archive::CpioEntry &entry) override {
    entries.push_back(entry);
    contents.push_back(std::string());
    return READ_DATA;
  }

  bool data(const archive::CpioEntry &, const uint8_t *data,
            size_t size) override {
    contents.back().append(reinterpret_cast<const char *>(data), size);
    return true;
  }

  std::vector<archive::CpioEntry> entries;
  std::vector<std::string> contents;
};

archive::CpioEntry entry(const std::string &name, uint32_t mode, uint64_t ino,
                         uint64_t size) {
  archive::CpioEntry result;
  result.name = name;
  result.mode = mode;
  result.ino = ino;
  result.nlink = 1;
  result.mtime = 1700000000;
  result.size = size;
  return result;
}

} // unnamed namespace

TEST("the cpio writer writes odc archives that the reader reads") {
  compress::MemorySink sink;
  archive::CpioWriter writer(sink);
  std::string error;
  REQUIRE(writer.addEntry(entry(".", 040755, 0, 0), error));
  REQUIRE(writer.addEntry(entry("./run", 0100755, 1, 5), error));
  const uint8_t *text = reinterpret_cast<const uint8_t *>("hello");
  REQUIRE(writer.writeData(text, 2, error));
  REQUIRE(writer.writeData(text + 2, 3, error));
  REQUIRE(writer.finish(error));

  const std::string bytes(sink.bytes.begin(), sink.bytes.end());
  CHECK_EQ(bytes.size() % 512, 0u);
  CHECK_EQ(bytes.substr(0, 78),
           std::string("070707" "000000" "000000" "040755" "000000" "000000"
                       "000001" "000000" "14524770400" "000002" "00000000000")
               + std::string(".\0", 2));

  Collector collector;
  archive::CpioReader reader(collector);
  REQUIRE(reader.feed(sink.bytes.data(), sink.bytes.size(), error));
  CHECK(reader.finished());
  REQUIRE(collector.entries.size() == 2u);
  CHECK_EQ(collector.entries[1].name, "./run");
  CHECK_EQ(collector.entries[1].mode, 0100755u);
  CHECK_EQ(collector.entries[1].mtime, 1700000000u);
  CHECK_EQ(collector.contents[1], "hello");

  // The trailer follows with the next inode.
  const size_t trailer = bytes.find("TRAILER!!!");
  REQUIRE(trailer != std::string::npos);
  CHECK_EQ(bytes.substr(trailer - 76 + 12, 6), "000002");
}

TEST("the cpio writer refuses wrong sizes and fields that do not fit") {
  compress::MemorySink sink;
  archive::CpioWriter writer(sink);
  std::string error;
  CHECK(!writer.addEntry(entry("big", 0100644, 01000000, 0), error));
  CHECK_EQ(error, "a value of 'big' is too large for cpio");
  CHECK(!writer.addEntry(entry("", 0100644, 1, 0), error));
  REQUIRE(writer.addEntry(entry("a", 0100644, 1, 1), error));
  CHECK(!writer.addEntry(entry("b", 0100644, 2, 0), error));
  CHECK_EQ(error, "the data of a cpio entry is not complete");
  CHECK(!writer.finish(error));
  const uint8_t data[2] = {0, 0};
  CHECK(!writer.writeData(data, 2, error));
  CHECK_EQ(error, "a cpio entry has more data than its size");
}

TEST("the padding behind a trailer at a block boundary") {
  // The header of "a" with 'size' bytes and that of the trailer take 76 + 2
  // and 76 + 11 bytes; 'size' makes the archive end at 512.
  const uint64_t size = 512 - (76 + 2) - (76 + 11);

  for (const archive::CpioPadding padding :
       {archive::PAD_TO_BLOCK, archive::PAD_PAST_TRAILER}) {
    compress::MemorySink sink;
    archive::CpioWriter writer(sink, padding);
    std::string error;
    REQUIRE(writer.addEntry(entry("a", 0100644, 0, size), error));
    const std::vector<uint8_t> data(size, 'x');
    REQUIRE(writer.writeData(data.data(), data.size(), error));
    REQUIRE(writer.finish(error));
    CHECK_EQ(sink.bytes.size(),
             padding == archive::PAD_TO_BLOCK ? 512u : 1024u);
  }
}

TEST("the padding elsewhere does not depend on the rule") {
  for (const archive::CpioPadding padding :
       {archive::PAD_TO_BLOCK, archive::PAD_PAST_TRAILER}) {
    compress::MemorySink sink;
    archive::CpioWriter writer(sink, padding);
    std::string error;
    REQUIRE(writer.addEntry(entry(".", 040755, 0, 0), error));
    REQUIRE(writer.finish(error));
    CHECK_EQ(sink.bytes.size(), 512u);
  }
}

TEST("the trailer takes the largest inode if it has no successor") {
  compress::MemorySink sink;
  archive::CpioWriter writer(sink);
  std::string error;
  REQUIRE(writer.addEntry(entry("a", 0100644, 0777777, 0), error));
  REQUIRE(writer.finish(error));

  const std::string bytes(sink.bytes.begin(), sink.bytes.end());
  const size_t trailer = bytes.find("TRAILER!!!");
  REQUIRE(trailer != std::string::npos);
  CHECK_EQ(bytes.substr(trailer - 76 + 12, 6), "777777");
}

TEST("the name of the trailer is refused for an entry") {
  compress::MemorySink sink;
  archive::CpioWriter writer(sink);
  std::string error;
  CHECK(!writer.addEntry(entry("TRAILER!!!", 0100644, 0, 0), error));
  CHECK_EQ(error, "the cpio name 'TRAILER!!!' is reserved");
  CHECK(sink.bytes.empty());

  // Longer names are ordinary ones.
  REQUIRE(writer.addEntry(entry("./TRAILER!!!", 0100644, 1, 0), error));
  REQUIRE(writer.addEntry(entry("dir/TRAILER!!!", 0100644, 2, 0), error));
  REQUIRE(writer.addEntry(entry("last", 0100644, 3, 0), error));
  REQUIRE(writer.finish(error));

  Collector collector;
  archive::CpioReader reader(collector);
  REQUIRE(reader.feed(sink.bytes.data(), sink.bytes.size(), error));
  CHECK(reader.finished());
  REQUIRE(collector.entries.size() == 3u);
  CHECK_EQ(collector.entries[2].name, "last");
}
