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
#include "common/formats/archive/xar.h"

#include <cstring>

#include "common/formats/compress/sink.h"
#include "common/tests/harness/fixtures.h"
#include "test-framework/test.h"

namespace {

std::vector<harness::Case> loaded() { return harness::loadCases("xarodd"); }

// The name is a C string: GCC 16 warns (-Wdangling-reference) when a
// std::string temporary is passed to a function that returns a reference.
const harness::Case &find(const std::vector<harness::Case> &cases,
                          const char *name) {
  for (const harness::Case &entry : cases) {
    if (entry.name == name)
      return entry;
  }

  FAIL(std::string("no case ") + name);
  return cases[0];
}

} // unnamed namespace

// The archives are written by tests/scripts/fixtures/xarodd.py.
TEST("the XAR reader names what is wrong in the table of contents") {
  struct Row {
    const char *name;
    const char *error;
  };
  const Row rows[] = {
      {"no-offset", "has no <offset>"},
      {"bad-number", "invalid <offset>"},
      {"number-too-long", "invalid <offset>"},
      {"number-too-large", "invalid <offset>"},
      {"no-name", "has no name"},
      {"empty-name", "has no name"},
      {"base64-invalid", "invalid name"},
      {"nested-too-deep", "nested too deep"},
      {"checksum-beyond-archive", "checksum of the XAR table of contents is "
                                  "cut off"},
      {"checksum-overflow", "checksum of the XAR table of contents is cut "
                            "off"},
      {"header-size-27", "invalid XAR header size"},
      {"version-0", "unsupported XAR version 0"},
      {"version-2", "unsupported XAR version 2"},
      {"checksum-one-too-far", "checksum of the XAR table of contents is "
                               "cut off"},
      {"not-a-toc", ""},
      {"no-toc-element", ""}};
  std::vector<harness::Case> cases = loaded();

  for (const Row &row : rows) {
    ut::Context context(row.name);
    const harness::Case &entry = find(cases, row.name);
    archive::MemorySource source(entry.input);
    archive::XarReader reader;
    std::string error;
    CHECK(!reader.open(source, error));
    CHECK(!error.empty());
    CHECK_CONTAINS(error, row.error);
    CHECK(reader.files().empty());
  }
}

// The words and the byte offsets of the errors of the XML reader in the
// message.
TEST("the XAR reader words the errors of the table of contents as XML") {
  const struct {
    const char *name;
    const char *error;
  } rows[] = {
      {"xml-text", "no root element at offset 0"},
      {"xml-mismatch", "mismatched end tag at offset 15"},
      {"xml-unterminated", "unterminated element at offset 10"},
      {"xml-entity", "unknown entity at offset 10"},
      {"xml-reference", "invalid character reference at offset 10"},
      {"xml-attribute", "attribute given twice at offset 21"},
      {"xml-name", "name expected at offset 6"},
      {"xml-start-tag", "unterminated start tag at offset 9"},
      {"xml-slash", "'>' expected after '/' at offset 9"},
      {"xml-space",
       "white space expected between attributes at offset 15"},
      {"xml-equals", "'=' expected after an attribute name at offset 11"},
      {"xml-quote", "quoted attribute value expected at offset 12"},
      {"xml-unterminated-attribute",
       "unterminated attribute value at offset 14"},
      {"xml-lt-attribute", "'<' in an attribute value at offset 13"},
      {"xml-end-tag", "'>' expected in the end tag at offset 16"},
      {"xml-comment", "unterminated comment at offset 11"},
      {"xml-pi", "unterminated processing instruction at offset 8"},
      {"xml-cdata", "unterminated CDATA section at offset 15"},
      {"xml-doctype", "unterminated DOCTYPE at offset 11"},
      {"xml-unterminated-entity", "unterminated entity at offset 5"},
      {"xml-no-root", "no root element at offset 10"},
      {"xml-after-root", "data after the root element at offset 11"},
      {"xml-after-root-open", "data after the root element at offset 6"},
      {"xml-too-deep", "elements nested too deep at offset 771"}};
  std::vector<harness::Case> cases = loaded();

  for (const auto &row : rows) {
    ut::Context context(row.name);
    const harness::Case &entry = find(cases, row.name);
    archive::MemorySource source(entry.input);
    archive::XarReader reader;
    std::string error;
    CHECK(!reader.open(source, error));
    CHECK_EQ(error,
             std::string("invalid XAR table of contents: ") + row.error);
  }
}

TEST("a checksum that ends at the end of the archive is not cut off") {
  std::vector<harness::Case> cases = loaded();
  const harness::Case &entry = find(cases, "checksum-ends-at-the-end");
  archive::MemorySource source(entry.input);
  archive::XarReader reader;
  std::string error;
  // The bytes at the end are not the digest, so it does not match, but the
  // range is inside the archive: this is not the failure of the range.
  CHECK(!reader.open(source, error));
  CHECK_NOT_CONTAINS(error, "cut off");
  CHECK(!error.empty());
}

TEST("the XAR reader reads base64 names, directories and odd encodings") {
  std::vector<harness::Case> cases = loaded();
  archive::XarReader reader;
  std::string error;

  {
    const harness::Case &entry = find(cases, "base64-name");
    archive::MemorySource source(entry.input);
    REQUIRE(reader.open(source, error));
    REQUIRE(reader.files().size() == 1);
    CHECK_EQ(reader.files()[0].path, "caf\xc3\xa9");
  }

  {
    const harness::Case &entry = find(cases, "directory-with-children");
    archive::MemorySource source(entry.input);
    REQUIRE(reader.open(source, error));
    REQUIRE(reader.files().size() == 3);
    CHECK_EQ(reader.files()[0].path, "dir");
    CHECK_EQ(reader.files()[1].path, "dir/sub");
    CHECK_EQ(reader.files()[2].path, "dir/sub/file");
    CHECK(reader.find("dir/sub/file") != nullptr);
    CHECK(reader.find("sub/file") == nullptr);
  }

  {
    const harness::Case &entry = find(cases, "unknown-encoding");
    archive::MemorySource source(entry.input);
    REQUIRE(reader.open(source, error));
    CHECK_EQ(reader.files()[0].encoding, archive::XarFile::UNKNOWN_ENCODING);
  }

  {
    const harness::Case &entry = find(cases, "encodings");
    archive::MemorySource source(entry.input);
    REQUIRE(reader.open(source, error));
    REQUIRE(reader.files().size() == 5);
    CHECK_EQ(reader.files()[0].encoding, archive::XarFile::ZLIB);
    CHECK_EQ(reader.files()[1].encoding, archive::XarFile::BZIP2);
    CHECK_EQ(reader.files()[2].encoding, archive::XarFile::XZ);
    CHECK_EQ(reader.files()[3].encoding, archive::XarFile::LZMA);
    CHECK_EQ(reader.files()[4].encoding, archive::XarFile::STORED);
  }

  {
    // 58 levels of directories are below the limit of 60.
    const harness::Case &entry = find(cases, "nested-deep-enough");
    archive::MemorySource source(entry.input);
    REQUIRE(reader.open(source, error));
    CHECK_EQ(reader.files().size(), 253u);
  }
}

TEST("the XAR reader says where the data of a file is, and when it is not") {
  std::vector<harness::Case> cases = loaded();
  std::string error;
  archive::XarReader reader;

  {
    const harness::Case &entry = find(cases, "good");
    archive::MemorySource source(entry.input);
    REQUIRE(reader.open(source, error));
    const archive::XarFile *file = reader.find("file");
    REQUIRE(file != nullptr);
    uint64_t offset = 0, length = 0;
    REQUIRE(reader.dataRange(*file, offset, length, error));
    CHECK_EQ(length, 4u);
    uint8_t bytes[4];
    REQUIRE(source.read(offset, bytes, 4, error));
    CHECK(memcmp(bytes, "abcd", 4) == 0);
  }

  {
    const harness::Case &entry = find(cases, "no-data");
    archive::MemorySource source(entry.input);
    REQUIRE(reader.open(source, error));
    uint64_t offset, length;
    CHECK(!reader.dataRange(reader.files()[0], offset, length, error));
    CHECK_CONTAINS(error, "has no data");
  }

  {
    const harness::Case &entry = find(cases, "data-beyond-archive");
    archive::MemorySource source(entry.input);
    REQUIRE(reader.open(source, error));
    uint64_t offset, length;
    CHECK(!reader.dataRange(reader.files()[0], offset, length, error));
    CHECK(!error.empty());
  }
}

// The archives are written by tests/scripts/fixtures/xardata.py. Python
// decoded the members.
TEST("XarReader::readData decodes every encoding and checks the size") {
  const std::vector<harness::Case> cases = harness::loadCases("xardata");
  size_t good = 0, bad = 0;

  for (const harness::Case &entry : cases) {
    ut::Context context(entry.name);
    archive::MemorySource source(entry.input);
    archive::XarReader reader;
    std::string error;
    REQUIRE(reader.open(source, error));
    REQUIRE(reader.files().size() == 1);
    compress::MemorySink sink;
    const bool ok = reader.readData(reader.files()[0], sink, error);
    CHECK_EQ(ok, entry.ok);

    if (ok) {
      CHECK(sink.bytes == entry.expected);
      good++;
    } else {
      CHECK_CONTAINS(error, "'file'");
      bad++;
    }
  }

  CHECK(good >= 12);
  CHECK(bad >= 20);
}

TEST("XarReader::readData names the reason, and stops a member that decodes "
     "to more than its size") {
  const std::vector<harness::Case> cases = harness::loadCases("xardata");
  std::string error;

  for (const char *name : {"small-zlib", "bomb-zlib"}) {
    ut::Context context(name);
    archive::MemorySource source(find(cases, name).input);
    archive::XarReader reader;
    REQUIRE(reader.open(source, error));
    compress::MemorySink sink;
    CHECK(!reader.readData(reader.files()[0], sink, error));
    CHECK_CONTAINS(error, "more than its size");
    // Nothing beyond the size reached the sink.
    CHECK(sink.bytes.size() <= reader.files()[0].size);
  }

  {
    archive::MemorySource source(find(cases, "large-xz").input);
    archive::XarReader reader;
    REQUIRE(reader.open(source, error));
    compress::MemorySink sink;
    CHECK(!reader.readData(reader.files()[0], sink, error));
    CHECK_CONTAINS(error, "but its size is");
  }

  {
    archive::MemorySource source(find(cases, "unknown-encoding").input);
    archive::XarReader reader;
    REQUIRE(reader.open(source, error));
    compress::MemorySink sink;
    CHECK(!reader.readData(reader.files()[0], sink, error));
    CHECK_CONTAINS(error, "unknown encoding");
  }
}
