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

#include "common/formats/archive/aea.h"
#include "common/formats/archive/aar.h"
#include "common/formats/archive/file-source.h"

#include <algorithm>
#include <cstdlib>
#include <sstream>

#include "common/formats/compress/lzfse.h"
#include "common/tests/harness/fixtures.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

typedef std::vector<uint8_t> Bytes;

std::vector<std::string> splitTabs(const std::string &line) {
  std::vector<std::string> fields;
  std::string field;
  std::istringstream stream(line);

  while (std::getline(stream, field, '\t'))
    fields.push_back(field);

  return fields;
}

std::string hex(const uint8_t *data, size_t size) {
  static const char Digits[] = "0123456789abcdef";
  std::string text;

  for (size_t i = 0; i < size; i++) {
    text += Digits[data[i] >> 4];
    text += Digits[data[i] & 15];
  }

  return text;
}

// Counts the entries of the payload of a real file and checks their order:
// bytewise sorted by path, a parent before its children.
class RealHandler : public archive::AarHandler {
public:
  RealHandler() : directories(0), files(0), links(0), others(0), sorted(true) {}

  Action entry(const archive::AarEntry &e) override {
    if (e.isDirectory())
      directories++;
    else if (e.isRegular())
      files++;
    else if (e.isSymlink())
      links++;
    else
      others++;

    if (!previous.empty() && !(previous < e.path))
      sorted = false;

    previous = e.path;
    return SKIP_DATA;
  }

  size_t directories, files, links, others;
  bool sorted;
  std::string previous;
};

const archive::AeaSegment *find(const std::vector<archive::AeaSegment> &list,
                                size_t index) {
  return index < list.size() ? &list[index] : nullptr;
}

// What must hold for every listing, whatever the input was.
void checkConsistent(const archive::AeaInfo &info,
                     const std::vector<archive::AeaSegment> &segments,
                     uint64_t fileSize) {
  uint64_t start = 0;
  uint64_t end = 0;

  for (size_t i = 0; i < segments.size(); i++) {
    const archive::AeaSegment &s = segments[i];
    CHECK_EQ(s.start, start);
    CHECK(s.size != 0);
    CHECK(s.storedSize != 0);
    CHECK(s.offset >= end);
    CHECK(s.offset + s.storedSize <= fileSize);
    CHECK_EQ(s.raw, s.size == s.storedSize);
    start += s.size;
    end = s.offset + s.storedSize;
  }

  CHECK_EQ(start, info.payloadSize);
}

} // unnamed namespace

// The listings come from a reader in Python that is separate from the code
// that is tested and that reads Xcode_27.3.aea as well
// (tests/scripts/fixtures/aea.py). The files are written by a small writer.
TEST("the AEA reader lists and decodes the segments of the fixtures") {
  std::vector<harness::Case> cases = harness::loadCases("aea");
  size_t listed = 0;

  for (const harness::Case &entry : cases) {
    ut::Context context(entry.name);
    archive::MemorySource source(entry.input);
    archive::AeaInfo info;
    std::vector<archive::AeaSegment> segments;
    std::string error;
    bool ok = archive::listAeaSegments(source, info, segments, error);
    CHECK_EQ(ok, entry.ok);

    if (!ok) {
      CHECK(!error.empty());
      CHECK(segments.empty());
      continue;
    }

    listed++;
    std::istringstream expected(
        std::string(entry.expected.begin(), entry.expected.end()));
    std::string line;
    REQUIRE(std::getline(expected, line));
    std::vector<std::string> head = splitTabs(line);
    REQUIRE(head.size() == 5);
    CHECK_EQ(std::to_string(info.payloadSize), head[1]);
    CHECK_EQ(std::to_string(info.containerSize), head[2]);
    CHECK_EQ(std::to_string(info.segmentSize), head[3]);
    CHECK_EQ(std::to_string(info.segmentsPerCluster), head[4]);
    CHECK(info.containerSize <= entry.input.size());
    checkConsistent(info, segments, entry.input.size());

    Bytes payload = harness::loadFile(ut::dataDir() + "/aea/" + entry.name +
                                      ".data");
    CHECK_EQ(payload.size(), info.payloadSize);
    size_t index = 0;

    while (std::getline(expected, line)) {
      std::vector<std::string> fields = splitTabs(line);
      REQUIRE(fields.size() == 7);
      REQUIRE(index < segments.size());
      const archive::AeaSegment &segment = segments[index++];
      ut::Context row("segment " + std::to_string(index - 1));
      CHECK_EQ(std::to_string(segment.offset), fields[0]);
      CHECK_EQ(std::to_string(segment.storedSize), fields[1]);
      CHECK_EQ(std::to_string(segment.size), fields[2]);
      CHECK_EQ(std::to_string(segment.start), fields[3]);
      CHECK_EQ(segment.raw ? "1" : "0", fields[4]);
      CHECK_EQ(hex(segment.checksum, sizeof(segment.checksum)), fields[5]);

      Bytes stored(static_cast<size_t>(segment.storedSize));
      REQUIRE(source.read(segment.offset, stored.data(), stored.size(),
                          error));
      Bytes out(static_cast<size_t>(segment.size));
      bool decoded = archive::decodeAeaSegment(segment, stored.data(),
                                               out.data(), true, error);
      CHECK_EQ(decoded, fields[6] == "ok");

      if (decoded) {
        REQUIRE(segment.start + segment.size <= payload.size());
        CHECK(std::equal(out.begin(), out.end(),
                         payload.begin() + static_cast<long>(segment.start)));
      } else {
        CHECK(!error.empty());
      }

      // Without the check, a wrong SHA-256 is not found.
      std::fill(out.begin(), out.end(), uint8_t(0));
      bool unchecked = archive::decodeAeaSegment(segment, stored.data(),
                                                 out.data(), false, error);
      CHECK_EQ(unchecked, fields[6] != "fail");

      if (unchecked)
        CHECK_EQ(archive::checkAeaSegment(segment, out.data()),
                 fields[6] == "ok");
    }

    CHECK_EQ(index, segments.size());
  }

  CHECK_EQ(listed, 24u);
}

// The files with LZFSE segments are written by scripts/fixtures/aea.py (the
// segments hold stored and LZVN blocks; the payload is saved with them).
TEST("the AEA reader reads LZFSE segments with the library, and says what "
     "it needs without it") {
  size_t checked = 0;

  for (const harness::Case &entry : harness::loadCases("aealzfse")) {
    ut::Context context(entry.name);
    archive::MemorySource source(entry.input);
    archive::AeaInfo info;
    std::vector<archive::AeaSegment> segments;
    std::string error;
    const bool listed = archive::listAeaSegments(source, info, segments, error);

    if (!compress::lzfseAvailable()) {
      CHECK(!listed);
      CHECK(info.unsupportedCompression);
      CHECK_CONTAINS(error, "LZFSE=1");
      checked++;
      continue;
    }

    REQUIRE(listed);
    CHECK_EQ(info.compression, archive::AeaCompressionLzfse);
    Bytes payload;
    bool good = true;

    for (const archive::AeaSegment &segment : segments) {
      Bytes stored(static_cast<size_t>(segment.storedSize));
      REQUIRE(source.read(segment.offset, stored.data(), stored.size(),
                          error));
      Bytes out(static_cast<size_t>(segment.size));

      if (!archive::decodeAeaSegment(segment, stored.data(), out.data(), true,
                                     error)) {
        good = false;
        CHECK(!error.empty());
        break;
      }

      payload.insert(payload.end(), out.begin(), out.end());
    }

    CHECK_EQ(good, entry.ok);

    if (entry.ok)
      CHECK(payload == entry.expected);

    checked++;
  }

  CHECK_EQ(checked, 6u);
}

TEST("the AEA reader finds the same segments in a window of a larger file") {
  std::vector<harness::Case> cases = harness::loadCases("aea");

  for (const harness::Case &entry : cases) {
    if (entry.name != "mixed")
      continue;

    Bytes file(100, 0xaa);
    file.insert(file.end(), entry.input.begin(), entry.input.end());
    file.insert(file.end(), 50, 0xbb);
    archive::MemorySource whole(file);
    archive::SliceSource window(whole, 100, entry.input.size());
    archive::AeaInfo info, plainInfo;
    std::vector<archive::AeaSegment> segments, plain;
    std::string error;
    archive::MemorySource direct(entry.input);
    REQUIRE(archive::listAeaSegments(window, info, segments, error));
    REQUIRE(archive::listAeaSegments(direct, plainInfo, plain, error));
    CHECK_EQ(segments.size(), plain.size());
    CHECK_EQ(segments.size(), 5u);

    for (size_t i = 0; i < segments.size(); i++)
      CHECK_EQ(segments[i].offset, plain[i].offset);

    // Without the window, the 100 bytes in front are not an AEA file.
    CHECK(!archive::listAeaSegments(whole, info, segments, error));
  }
}

// A file that is cut anywhere is refused: the root header knows the size of
// the whole file.
TEST("the AEA reader refuses every prefix of a file") {
  std::vector<harness::Case> cases = harness::loadCases("aea");
  size_t checked = 0;

  for (const harness::Case &entry : cases) {
    if (!entry.ok || entry.input.size() > 7000 ||
        (entry.name != "small" && entry.name != "one-segment" &&
         entry.name != "tiny-segments" && entry.name != "empty-payload"))
      continue;

    for (size_t length = 0; length < entry.input.size(); length++) {
      ut::Context context(entry.name + ", " + std::to_string(length) +
                          " bytes");
      archive::MemorySource source(entry.input.data(), length);
      archive::AeaInfo info;
      std::vector<archive::AeaSegment> segments;
      std::string error;
      CHECK(!archive::listAeaSegments(source, info, segments, error));
      CHECK(!error.empty());
      CHECK(segments.empty());
      checked++;
    }
  }

  CHECK(checked > 8000);
}

// Whatever a change of a byte does to the headers, the reader must not read
// outside of the file, and what it lists must be consistent.
TEST("the AEA reader copes with any byte changed in a small file") {
  std::vector<harness::Case> cases = harness::loadCases("aea");

  for (const harness::Case &entry : cases) {
    if (entry.name != "small")
      continue;

    size_t accepted = 0;

    for (size_t i = 0; i < entry.input.size(); i++) {
      for (uint8_t change : {uint8_t(0x01), uint8_t(0x80), uint8_t(0xff)}) {
        ut::Context context("byte " + std::to_string(i) + " xor " +
                            std::to_string(change));
        Bytes input = entry.input;
        input[i] ^= change;
        archive::MemorySource source(input);
        archive::AeaInfo info;
        std::vector<archive::AeaSegment> segments;
        std::string error;

        if (archive::listAeaSegments(source, info, segments, error)) {
          accepted++;
          checkConsistent(info, segments, input.size());

          for (const archive::AeaSegment &segment : segments) {
            Bytes out(static_cast<size_t>(segment.size));
            archive::decodeAeaSegment(
                segment, input.data() + segment.offset, out.data(), true,
                error);
          }
        } else {
          CHECK(!error.empty());
        }
      }
    }

    // Bytes that no check looks at: the signature, the unused bytes, the
    // MACs and the data of raw segments before the checksum.
    CHECK(accepted > 100);
  }
}

TEST("the AEA reader says why it does not read a profile") {
  std::vector<harness::Case> cases = harness::loadCases("aea");

  for (const harness::Case &entry : cases) {
    if (entry.name != "invalid-profile-1" &&
        entry.name != "invalid-profile-2-encrypted")
      continue;

    ut::Context context(entry.name);
    archive::MemorySource source(entry.input);
    archive::AeaInfo info;
    std::vector<archive::AeaSegment> segments;
    std::string error;
    CHECK(!archive::listAeaSegments(source, info, segments, error));
    CHECK_CONTAINS(error, "profile");
    CHECK_CONTAINS(error, "not encrypted");
  }
}

TEST("the AEA reader finds a corrupt segment by its checksum") {
  std::vector<harness::Case> cases = harness::loadCases("aea");

  for (const harness::Case &entry : cases) {
    if (entry.name != "random-raw")
      continue;

    // All segments are raw: a changed byte decodes, and only the SHA-256
    // knows.
    Bytes input = entry.input;
    archive::MemorySource before(input);
    archive::AeaInfo info;
    std::vector<archive::AeaSegment> segments;
    std::string error;
    REQUIRE(archive::listAeaSegments(before, info, segments, error));
    REQUIRE(segments.size() == 4);
    CHECK(segments[0].raw);
    input[segments[1].offset + 100] ^= 1;
    archive::MemorySource after(input);
    REQUIRE(archive::listAeaSegments(after, info, segments, error));

    for (size_t i = 0; i < segments.size(); i++) {
      Bytes out(static_cast<size_t>(segments[i].size));
      bool ok = archive::decodeAeaSegment(
          segments[i], input.data() + segments[i].offset, out.data(), true,
          error);
      CHECK_EQ(ok, i != 1);

      if (i == 1)
        CHECK_CONTAINS(error, "SHA-256");
    }
  }
}

// Xcode_27.3.aea (not part of the repository): the listing and a sample of
// the segments, and with OSXCROSS_TOOLS_TEST_AEA_ALL=1 every segment.
TEST("the AEA reader reads a real Xcode file") {
  const char *path = getenv("OSXCROSS_TOOLS_TEST_AEA");

  if (path == nullptr || *path == 0)
    SKIP("OSXCROSS_TOOLS_TEST_AEA is not set");

  const bool all = getenv("OSXCROSS_TOOLS_TEST_AEA_ALL") != nullptr;

  archive::FileSource source;
  std::string error;
  REQUIRE(source.open(path, error));

  archive::AeaInfo info;
  std::vector<archive::AeaSegment> segments;
  REQUIRE(archive::listAeaSegments(source, info, segments, error));
  checkConsistent(info, segments, source.size());
  CHECK_EQ(info.segmentSize, 16777216u);
  CHECK_EQ(info.segmentsPerCluster, 256u);
  REQUIRE(find(segments, 0) != nullptr);
  CHECK_EQ(segments[0].offset, 22582u);

  size_t decoded = 0;

  for (size_t i = 0; i < segments.size(); i++) {
    if (!all && i % 37 != 0 && i + 1 != segments.size() && i != 508)
      continue;

    ut::Context context("segment " + std::to_string(i));
    Bytes stored(static_cast<size_t>(segments[i].storedSize));
    Bytes out(static_cast<size_t>(segments[i].size));
    REQUIRE(source.read(segments[i].offset, stored.data(), stored.size(),
                        error));
    CHECK(archive::decodeAeaSegment(segments[i], stored.data(), out.data(),
                                    true, error));
    decoded++;
  }

  CHECK(decoded >= 17);

  // The payload is an Apple Archive: the records of the first segments, which
  // the Python reader of tests/scripts/aar-list.py sees as well, and with
  // OSXCROSS_TOOLS_TEST_AEA_ALL=1 all of them (167 552 for Xcode 27.3).
  RealHandler handler;
  archive::AarReader reader(handler);
  const size_t limit = all ? segments.size() : 6;

  for (size_t i = 0; i < limit; i++) {
    ut::Context context("segment " + std::to_string(i));
    Bytes stored(static_cast<size_t>(segments[i].storedSize));
    Bytes out(static_cast<size_t>(segments[i].size));
    REQUIRE(source.read(segments[i].offset, stored.data(), stored.size(),
                        error));
    REQUIRE(archive::decodeAeaSegment(segments[i], stored.data(), out.data(),
                                      true, error));
    REQUIRE(reader.feed(out.data(), out.size(), error));
    CHECK_EQ(reader.offset(), segments[i].start + segments[i].size);
  }

  CHECK(handler.sorted);
  CHECK_EQ(handler.others, 0u);

  if (all) {
    CHECK(reader.finish(error));
    CHECK_EQ(reader.offset(), info.payloadSize);
    CHECK(handler.directories + handler.files + handler.links > 100000);

    // Xcode_27.3.aea, as the Python reader counts it.
    if (info.payloadSize == 10466523582ull) {
      CHECK_EQ(handler.directories, 30087u);
      CHECK_EQ(handler.files, 126208u);
      CHECK_EQ(handler.links, 11257u);
    }
  } else {
    CHECK(handler.directories + handler.files + handler.links > 100);
  }
}

TEST("the AEA reader says that a segment reaches beyond the file by one byte") {
  std::vector<harness::Case> cases = harness::loadCases("aea");

  for (const harness::Case &entry : cases) {
    if (entry.name != "invalid-slot-stored-one-too-many")
      continue;

    archive::MemorySource source(entry.input);
    archive::AeaInfo info;
    std::vector<archive::AeaSegment> segments;
    std::string error;
    CHECK(!archive::listAeaSegments(source, info, segments, error));
    CHECK_CONTAINS(error, "not inside");
    return;
  }

  FAIL("no case");
}
