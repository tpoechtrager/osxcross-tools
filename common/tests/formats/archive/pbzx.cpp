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

#include "common/formats/archive/pbzx.h"

#include <sstream>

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

} // unnamed namespace

// The streams are written by tests/scripts/fixtures/pbzx.py with Python's
// lzma. The listing is what the writer put in; the data is the payload.
TEST("the pbzx reader lists and decodes the chunks of the fixtures") {
  std::vector<harness::Case> cases = harness::loadCases("pbzx");
  size_t listed = 0;

  for (const harness::Case &entry : cases) {
    ut::Context context(entry.name);
    archive::MemorySource source(entry.input);
    std::vector<archive::PbzxChunk> chunks;
    std::string error;
    bool ok = archive::listPbzxChunks(source, chunks, error);
    CHECK_EQ(ok, entry.ok);

    if (!ok) {
      CHECK(!error.empty());
      CHECK(chunks.empty());
      continue;
    }

    listed++;
    std::istringstream expected(
        std::string(entry.expected.begin(), entry.expected.end()));
    std::string line;
    size_t index = 0;
    Bytes payload;

    if (entry.name != "no-chunks")
      payload = harness::loadFile(ut::dataDir() + "/pbzx/" + entry.name +
                                  ".data");

    while (std::getline(expected, line)) {
      std::vector<std::string> fields = splitTabs(line);
      REQUIRE(fields.size() == 6);
      REQUIRE(index < chunks.size());
      const archive::PbzxChunk &chunk = chunks[index++];
      ut::Context row("chunk " + std::to_string(index - 1));
      CHECK_EQ(std::to_string(chunk.offset), fields[0]);
      CHECK_EQ(std::to_string(chunk.storedSize), fields[1]);
      CHECK_EQ(std::to_string(chunk.size), fields[2]);
      CHECK_EQ(std::to_string(chunk.start), fields[3]);
      CHECK_EQ(chunk.raw ? "1" : "0", fields[4]);

      Bytes stored(static_cast<size_t>(chunk.storedSize));
      REQUIRE(source.read(chunk.offset, stored.data(), stored.size(), error));
      Bytes out(static_cast<size_t>(chunk.size));
      bool decoded =
          archive::decodePbzxChunk(chunk, stored.data(), out.data(), error);
      CHECK_EQ(decoded, fields[5] != "fail");

      if (decoded && fields[5] == "ok") {
        REQUIRE(chunk.start + chunk.size <= payload.size());
        CHECK(std::equal(out.begin(), out.end(),
                         payload.begin() + static_cast<long>(chunk.start)));
      } else if (!decoded) {
        CHECK(!error.empty());
      }
    }

    CHECK_EQ(index, chunks.size());
  }

  CHECK_EQ(listed, 16u);
}

TEST("the pbzx reader works on the Content of a window of a larger file") {
  std::vector<harness::Case> cases = harness::loadCases("pbzx");

  for (const harness::Case &entry : cases) {
    if (entry.name != "mixed")
      continue;

    // 100 bytes in front and 50 after, as in a XAR file.
    Bytes file(100, 0xaa);
    file.insert(file.end(), entry.input.begin(), entry.input.end());
    file.insert(file.end(), 50, 0xbb);
    archive::MemorySource whole(file);
    archive::SliceSource window(whole, 100, entry.input.size());
    std::vector<archive::PbzxChunk> chunks;
    std::string error;
    REQUIRE(archive::listPbzxChunks(window, chunks, error));
    CHECK_EQ(chunks.size(), 5u);

    // With the bytes after the last chunk, they are read as another chunk.
    archive::SliceSource tooLong(whole, 100, entry.input.size() + 50);
    CHECK(!archive::listPbzxChunks(tooLong, chunks, error));
    CHECK(chunks.empty());
  }
}
