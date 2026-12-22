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

#include <algorithm>
#include <sstream>

#include "common/base/util/bytes.h"
#include "common/formats/compress/zlib.h"
#include "common/formats/compress/xz.h"
#include "common/tests/harness/fixtures.h"
#include "common/tests/harness/xar-fixtures.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

typedef std::vector<uint8_t> Bytes;

const char *encodingName(archive::XarFile::Encoding encoding) {
  switch (encoding) {
  case archive::XarFile::STORED:
    return "STORED";
  case archive::XarFile::ZLIB:
    return "ZLIB";
  case archive::XarFile::BZIP2:
    return "BZIP2";
  case archive::XarFile::XZ:
    return "XZ";
  case archive::XarFile::LZMA:
    return "LZMA";
  default:
    return "UNKNOWN_ENCODING";
  }
}

std::vector<std::string> splitTabs(const std::string &line) {
  std::vector<std::string> fields;
  std::string field;
  std::istringstream stream(line);

  while (std::getline(stream, field, '\t'))
    fields.push_back(field);

  return fields;
}

} // unnamed namespace

// The listings come from the table of contents as ElementTree reads it, the
// data files from decoding with Python (see fixtures/xar.py).
TEST("the XAR reader lists the archives of the fixtures") {
  std::vector<harness::Case> cases = harness::loadCases("xar");
  size_t opened = 0;

  for (const harness::Case &entry : cases) {
    ut::Context context(entry.name);
    archive::MemorySource source(entry.input);
    archive::XarReader reader;
    std::string error;
    bool ok = reader.open(source, error);
    CHECK_EQ(ok, entry.ok);

    if (!ok) {
      CHECK(!error.empty());
      CHECK(reader.files().empty());
      continue;
    }

    if (!entry.ok)
      continue;

    opened++;
    // One entry for each line of the expectation.
    std::istringstream expected(
        std::string(entry.expected.begin(), entry.expected.end()));
    std::string line;
    size_t index = 0;

    while (std::getline(expected, line)) {
      std::vector<std::string> fields = splitTabs(line);
      REQUIRE(fields.size() == 7);
      REQUIRE(index < reader.files().size());
      const archive::XarFile &file = reader.files()[index++];
      ut::Context row(fields[0]);
      CHECK_EQ(file.path, fields[0]);
      CHECK_EQ(file.type, fields[1]);
      CHECK_EQ(std::string(encodingName(file.encoding)), fields[2]);
      CHECK_EQ(reader.find(file.path), &file);

      if (fields[6] == "-") {
        CHECK(!file.hasData);
        continue;
      }

      REQUIRE(file.hasData);
      CHECK_EQ(std::to_string(file.offset), fields[3]);
      CHECK_EQ(std::to_string(file.length), fields[4]);
      CHECK_EQ(std::to_string(file.size), fields[5]);

      uint64_t offset, length;
      std::string rangeError;
      bool inside = reader.dataRange(file, offset, length, rangeError);

      if (fields[6] == "!range") {
        CHECK(!inside);
        CHECK(!rangeError.empty());
        continue;
      }

      REQUIRE(inside);
      CHECK_EQ(offset, reader.heapOffset() + file.offset);

      // The data must decode to what Python decoded, for every encoding.
      compress::MemorySink decoded;
      REQUIRE(reader.readData(file, decoded, error));
      Bytes want = harness::loadFile(ut::dataDir() + "/xar/" + fields[6]);
      CHECK(decoded.bytes == want);
      CHECK_EQ(decoded.bytes.size(), file.size);
    }

    CHECK_EQ(index, reader.files().size());
  }

  // The archives of the writer in xar.py. Those of bsdtar are missing if it was
  // built without XAR, as on FreeBSD.
  CHECK(opened >= 8);
}

TEST("the XAR reader reads an Xcode style archive by name") {
  std::vector<harness::Case> cases = harness::loadCases("xar");

  for (const harness::Case &entry : cases) {
    // The ones with another digest of the table have a test of their own.
    if (entry.name.find("xip-") != 0 || entry.name == "xip-empty-content" ||
        entry.name == "xip-toc-sha256" || entry.name == "xip-toc-md5")
      continue;

    ut::Context context(entry.name);
    archive::MemorySource source(entry.input);
    archive::XarReader reader;
    std::string error;
    REQUIRE(reader.open(source, error));
    const archive::XarFile *content = reader.find("Content");
    const archive::XarFile *metadata = reader.find("Metadata");
    REQUIRE(content != nullptr);
    REQUIRE(metadata != nullptr);
    CHECK(reader.find("content") == nullptr);
    CHECK(reader.find("Metadata/") == nullptr);
    CHECK_EQ(content->encoding, archive::XarFile::STORED);
    CHECK_EQ(content->size, 300000u);
    CHECK_EQ(content->type, "file");
    CHECK_EQ(content->archivedChecksumStyle, "sha1");
    CHECK_EQ(content->archivedChecksum, std::string(40, '1'));
    CHECK_EQ(reader.tocChecksumStyle(), "sha1");
    CHECK_EQ(reader.headerChecksumAlgorithm(), 1u);
    CHECK_EQ(reader.files().size(), 2u);

    // The pbzx reader gets a window of the source.
    uint64_t offset, length;
    REQUIRE(reader.dataRange(*content, offset, length, error));
    archive::SliceSource window(source, offset, length);
    CHECK_EQ(window.size(), 300000u);
  }
}

TEST("the XAR reader opens an archive again and refuses a second source") {
  std::vector<harness::Case> cases = harness::loadCases("xar");
  const harness::Case *good = nullptr;

  for (const harness::Case &entry : cases) {
    if (entry.name == "xip-single-line")
      good = &entry;
  }

  REQUIRE(good != nullptr);
  archive::MemorySource source(good->input);
  archive::XarReader reader;
  std::string error;
  REQUIRE(reader.open(source, error));
  size_t count = reader.files().size();

  // A failed open leaves nothing from the earlier archive.
  Bytes bad(good->input);
  bad[0] = 'y';
  archive::MemorySource badSource(bad);
  CHECK(!reader.open(badSource, error));
  CHECK(reader.files().empty());
  REQUIRE(reader.open(source, error));
  CHECK_EQ(reader.files().size(), count);
}

TEST("the XAR reader checks the digest of the table of contents") {
  std::vector<harness::Case> cases = harness::loadCases("xar");
  size_t seen = 0;

  for (const harness::Case &entry : cases) {
    const bool wrong = entry.name.find("toc-checksum-") != std::string::npos;

    if (entry.name != "xip-toc-sha256" && entry.name != "xip-toc-md5" &&
        !wrong)
      continue;

    ut::Context context(entry.name);
    archive::MemorySource source(entry.input);
    archive::XarReader reader;
    std::string error;

    if (wrong) {
      // SHA-1 and SHA-256 digests that do not match.
      CHECK(!reader.open(source, error));
      CHECK_CONTAINS(error, "checksum of the XAR table of contents");
    } else {
      // SHA-256 is checked and matches; MD5 is not checked.
      REQUIRE(reader.open(source, error));
      CHECK_EQ(reader.tocChecksumStyle(),
               entry.name == "xip-toc-md5" ? "md5" : "sha256");
    }

    seen++;
  }

  CHECK_EQ(seen, 4u);
}

// The expected values are written by tests/scripts/fixtures/xarmeta.py from
// the table that it wrote, with Python's calendar module for the times.
TEST("the XAR reader reads the metadata of the entries") {
  std::vector<harness::Case> cases = harness::loadCases("xarmeta");
  size_t checked = 0;

  for (const harness::Case &entry : cases) {
    ut::Context context(entry.name);
    REQUIRE(entry.ok);
    archive::MemorySource source(entry.input);
    archive::XarReader reader;
    std::string error;
    REQUIRE(reader.open(source, error));
    std::istringstream expected(
        std::string(entry.expected.begin(), entry.expected.end()));
    std::string line;
    size_t index = 0;

    while (std::getline(expected, line)) {
      std::vector<std::string> fields = splitTabs(line);
      REQUIRE(fields.size() == 12);
      REQUIRE(index < reader.files().size());
      const archive::XarFile &file = reader.files()[index++];
      ut::Context row(fields[0]);
      CHECK_EQ(file.path, fields[0]);
      CHECK_EQ(file.type, fields[1]);
      CHECK_EQ(file.typeLink.empty() ? std::string("-") : file.typeLink,
               fields[2]);
      CHECK_EQ(file.hasMode, fields[3] != "-");

      if (file.hasMode) {
        std::ostringstream mode;
        mode << std::oct << file.mode;
        CHECK_EQ(mode.str(), fields[3]);
      }

      CHECK_EQ(file.hasUid, fields[4] != "-");
      CHECK_EQ(file.hasGid, fields[5] != "-");

      if (file.hasUid)
        CHECK_EQ(std::to_string(file.uid), fields[4]);

      if (file.hasGid)
        CHECK_EQ(std::to_string(file.gid), fields[5]);

      CHECK_EQ(file.user.empty() ? std::string("-") : file.user, fields[6]);
      CHECK_EQ(file.group.empty() ? std::string("-") : file.group, fields[7]);
      CHECK_EQ(file.hasMtime, fields[8] != "-");

      if (file.hasMtime)
        CHECK_EQ(std::to_string(file.mtime), fields[8]);

      CHECK_EQ(file.linkType.empty() ? std::string("-") : file.linkType,
               fields[9]);
      CHECK_EQ(file.linkTarget.empty() ? std::string("-") : file.linkTarget,
               fields[10]);
      checked++;
    }

    CHECK_EQ(index, reader.files().size());

    // The styles of the signatures are in the first line.
    std::vector<std::string> first =
        splitTabs(std::string(entry.expected.begin(),
                              std::find(entry.expected.begin(),
                                        entry.expected.end(), '\n')));
    REQUIRE(first.size() == 12);
    std::string styles;

    for (const std::string &style : reader.signatureStyles())
      styles += (styles.empty() ? "" : ",") + style;

    CHECK_EQ(styles.empty() ? std::string("-") : styles, first[11]);
  }

  CHECK_EQ(checked, 9u);
}

TEST("the XAR reader keeps the white space of a link target") {
  const std::string table =
      "<file id=\"1\"><name>l</name><type>symlink</type>"
      "<link type=\"file\"> a b \n</link></file>";
  const std::string data = harness::makeXar(table, "");
  archive::MemorySource source(
      reinterpret_cast<const uint8_t *>(data.data()), data.size());
  archive::XarReader reader;
  std::string error;
  REQUIRE(reader.open(source, error));
  REQUIRE(reader.files().size() == 1);
  CHECK_EQ(reader.files()[0].linkTarget, " a b \n");
}

TEST("the XAR reader takes files at the deepest level and none below it") {
  for (unsigned levels : {archive::MaxXarDepth, archive::MaxXarDepth + 1}) {
    ut::Context context(std::to_string(levels));
    // The checksum makes <data> the deepest part of the table.
    std::string table = harness::makeFileElement("1", "f", 0, "x");

    for (unsigned i = 1; i < levels; ++i)
      table = "<file id=\"" + std::to_string(i + 1) +
              "\"><name>d</name><type>directory</type>" + table + "</file>";

    const std::string data = harness::makeXar(table, "x");
    archive::MemorySource source(
        reinterpret_cast<const uint8_t *>(data.data()), data.size());
    archive::XarReader reader;
    std::string error;
    CHECK_EQ(reader.open(source, error), levels == archive::MaxXarDepth);

    if (levels == archive::MaxXarDepth)
      CHECK_EQ(reader.files().size(), static_cast<size_t>(levels));
    else
      CHECK(!error.empty());
  }
}

TEST("the XAR reader limits the memory for the paths") {
  // A directory with a name of 60000 bytes, which each path in it repeats.
  // With the paths of 'entries' files the limit is reached and not passed.
  const std::string name(60000, 'd');
  const size_t entries =
      (archive::MaxXarPathBytes - name.size() - 1) / (name.size() + 2);

  for (const size_t count : {entries, entries + 1}) {
    ut::Context context(std::to_string(count));
    std::string table = "<file><name>" + name + "</name>";

    for (size_t i = 0; i < count; ++i)
      table += "<file><name>f</name></file>";

    // storeZlib() writes one block of less than 64 KiB.
    util::Bytes compressed;
    std::string error;
    const std::string toc = "<xar><toc>" + table + "</file></toc></xar>";
    REQUIRE(compress::encodeZlib(9,
                                 reinterpret_cast<const uint8_t *>(toc.data()),
                                 toc.size(), compressed, error));
    std::string data("xar!\x00\x1c\x00\x01", 8);

    for (uint64_t value : {static_cast<uint64_t>(compressed.size()),
                           static_cast<uint64_t>(toc.size())}) {
      for (int shift = 56; shift >= 0; shift -= 8)
        data += static_cast<char>((value >> shift) & 0xff);
    }

    data += std::string(4, '\0') + util::toString(compressed);
    archive::MemorySource source(
        reinterpret_cast<const uint8_t *>(data.data()), data.size());
    archive::XarReader reader;
    CHECK_EQ(reader.open(source, error), count == entries);

    if (count == entries)
      CHECK_EQ(reader.files().size(), count + 1);
    else
      CHECK_EQ(error, "the paths of the entries are too long");
  }
}

TEST("the XAR reader reports the size of the table of contents") {
  std::vector<harness::Case> cases = harness::loadCases("xarmeta");
  REQUIRE(!cases.empty());
  const harness::Case &entry = cases[0];
  archive::MemorySource source(entry.input);
  archive::XarReader reader;
  std::string error;
  REQUIRE(reader.open(source, error));
  // The header has the sizes (big-endian, at offsets 8 and 16).
  CHECK_EQ(reader.tocStoredSize(),
           (static_cast<uint64_t>(entry.input[14]) << 8) | entry.input[15]);
  CHECK_EQ(reader.tocDecodedSize(),
           (static_cast<uint64_t>(entry.input[22]) << 8) | entry.input[23]);
  CHECK_EQ(reader.heapOffset(), 28 + reader.tocStoredSize());
  CHECK(entry.input[8] == 0 && entry.input[9] == 0);
}
