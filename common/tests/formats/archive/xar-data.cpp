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

#include "common/formats/archive/xar-data.h"

#include "common/base/util/bytes.h"
#include "common/formats/archive/xar.h"
#include "common/tests/harness/xar-fixtures.h"
#include "test-framework/test.h"

namespace {

// The <toc> of an archive of 'files' with the heap 'heap'.
struct Table {
  Table(const std::string &files, const std::string &heap)
      : bytes(util::toBytes(harness::makeXar(files, heap))), source(bytes) {
    reader.setKeepTable(true);
    std::string error;
    valid = reader.open(source, error);

    if (valid)
      toc = reader.getTable().children.at(0);
  }

  util::Bytes bytes;
  archive::MemorySource source;
  archive::XarReader reader;
  xml::Element toc;
  bool valid;
};

std::string checkError(Table &table) {
  std::string error;
  return archive::checkXarData(table.toc, table.source,
                               table.reader.heapOffset(), error)
             ? std::string()
             : error;
}

} // unnamed namespace

TEST("data is checked and moved in the order of the old heap") {
  Table table(harness::makeFileElement("1", "b", 3, "second") +
                  harness::makeFileElement("2", "a", 0, "one"),
              "onesecond");
  REQUIRE(table.valid);
  CHECK_EQ(checkError(table), "");

  archive::XarWriter writer;
  archive::moveXarData(table.toc, table.source, table.reader.heapOffset(),
                       writer);
  std::string error;
  xml::Element root = archive::makeXarElement("xar");
  root.children.push_back(table.toc);
  REQUIRE(writer.prepare(std::move(root), "2023-11-14T22:13:20", error));
  compress::MemorySink sink;
  REQUIRE(writer.write(sink, error));

  archive::MemorySource source(sink.bytes);
  archive::XarReader reader;
  REQUIRE(reader.open(source, error));
  CHECK_EQ(reader.find("a")->offset, 20u); // behind the table checksum
  CHECK_EQ(reader.find("b")->offset, 23u);
}

TEST("data that changes while it is moved is an error") {
  Table table(harness::makeFileElement("1", "a", 0, "one"), "one");
  REQUIRE(table.valid);
  CHECK_EQ(checkError(table), "");

  archive::XarWriter writer;
  archive::moveXarData(table.toc, table.source, table.reader.heapOffset(),
                       writer);
  std::string error;
  xml::Element root = archive::makeXarElement("xar");
  root.children.push_back(table.toc);
  REQUIRE(writer.prepare(std::move(root), "2023-11-14T22:13:20", error));
  table.bytes[static_cast<size_t>(table.reader.heapOffset())] ^= 1;
  compress::MemorySink sink;
  CHECK(!writer.write(sink, error));
  CHECK_CONTAINS(error, "the input changed while it was copied");
}

TEST("a range with two offsets or checksums is refused") {
  for (const char *extra :
       {"<offset>0</offset>", "<length>1</length>",
        "<archived-checksum style=\"sha1\">0</archived-checksum>"}) {
    ut::Context context(extra);
    std::string element = harness::makeFileElement("1", "a", 0, "x");
    element.insert(element.find("</data>"), extra);
    Table table(element, "x");
    REQUIRE(table.valid);
    CHECK_CONTAINS(checkError(table), "> twice");
  }
}

TEST("overlapping, outside and damaged data is refused") {
  Table overlap(harness::makeFileElement("1", "a", 0, "abc") +
                    harness::makeFileElement("2", "b", 2, "cd"),
                "abcd");
  CHECK_EQ(checkError(overlap),
           "two members share or overlap a range of the heap");
  Table outside(harness::makeFileElement("1", "a", 2, "abc"), "abc");
  CHECK_EQ(checkError(outside), "a member is outside of the archive");
  Table damaged(harness::makeFileElement("1", "a", 0, "abc"), "abd");
  CHECK_EQ(checkError(damaged), "the checksum of a member does not match");
}
