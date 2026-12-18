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
#include <algorithm>

#include "common/formats/archive/aea.h"
#include "common/formats/archive/pbzx.h"
#include "common/formats/archive/xar.h"
#include "common/formats/archive/xml.h"
#include "common/tests/harness/failing.h"
#include "common/tests/harness/fixtures.h"
#include "test-framework/test.h"

// Readers of the containers are given what the fixtures hold with every byte
// of the headers changed and the file cut at every place of its start, and
// an input whose reads fail after any number of them. They must not read
// outside of their buffers (the sanitizers tell), must give a reason when
// they fail, and a list that they give must lie inside the input.

namespace {

typedef std::vector<uint8_t> Bytes;

const uint8_t Changes[] = {0x01, 0x20, 0x80, 0xff};

std::vector<harness::Case> smallCases(const std::string &directory,
                                      size_t limit, size_t atLeast) {
  std::vector<harness::Case> all = harness::loadCases(directory);
  std::vector<harness::Case> small;

  for (const harness::Case &entry : all) {
    if (entry.ok && entry.input.size() <= limit)
      small.push_back(entry);
  }

  REQUIRE(small.size() >= atLeast);
  return small;
}

} // unnamed namespace

TEST("xml: every prefix and every changed byte of small documents") {
  size_t tried = 0;

  for (const harness::Case &entry : smallCases("xml", 1200, 4)) {
    ut::Context context(entry.name);

    for (size_t length = 0; length <= entry.input.size(); length++) {
      archive::XmlNode root;
      std::string error;

      if (!archive::parseXml(entry.input.data(), length, root, error))
        CHECK(!error.empty());

      tried++;
    }

    for (size_t i = 0; i < entry.input.size(); i++) {
      for (uint8_t change : Changes) {
        Bytes input = entry.input;
        input[i] ^= change;
        archive::XmlNode root;
        std::string error;

        if (!archive::parseXml(input.data(), input.size(), root, error))
          CHECK(!error.empty());

        tried++;
      }
    }
  }

  CHECK(tried > 3000);
}

TEST("xar: every changed byte of the header and the start of the table") {
  size_t tried = 0;

  for (const harness::Case &entry : smallCases("xar", 400000, 3)) {
    ut::Context context(entry.name);
    const size_t head = std::min<size_t>(entry.input.size(), 400);

    for (size_t length = 0; length < head; length++) {
      archive::MemorySource source(entry.input.data(), length);
      archive::XarReader reader;
      std::string error;

      if (!reader.open(source, error))
        CHECK(!error.empty());

      tried++;
    }

    for (size_t i = 0; i < head; i++) {
      for (uint8_t change : Changes) {
        Bytes input = entry.input;
        input[i] ^= change;
        archive::MemorySource source(input);
        archive::XarReader reader;
        std::string error;

        if (reader.open(source, error)) {
          // What it lists lies inside the source.
          for (const archive::XarFile &file : reader.files()) {
            uint64_t offset, length;
            std::string ignored;

            if (file.hasData &&
                reader.dataRange(file, offset, length, ignored))
              CHECK(offset + length <= input.size());
          }
        } else {
          CHECK(!error.empty());
        }

        tried++;
      }
    }
  }

  CHECK(tried > 1500);
}

TEST("xar, pbzx and aea: a source that fails after any number of reads") {
  for (const char *directory : {"xar", "pbzx", "aea"}) {
    ut::Context context(directory);
    size_t checked = 0;

    for (const harness::Case &entry : smallCases(directory, 400000, 2)) {
      archive::MemorySource memory(entry.input);

      for (size_t good = 0; good < 12; good++) {
        harness::FailingSource source(memory, good);
        std::string error;
        bool ok;

        if (std::string(directory) == "xar") {
          archive::XarReader reader;
          ok = reader.open(source, error);
        } else if (std::string(directory) == "pbzx") {
          std::vector<archive::PbzxChunk> chunks;
          ok = archive::listPbzxChunks(source, chunks, error);

          if (!ok)
            CHECK(chunks.empty());
        } else {
          archive::AeaInfo info;
          std::vector<archive::AeaSegment> segments;
          ok = archive::listAeaSegments(source, info, segments, error);

          if (!ok)
            CHECK(segments.empty());
        }

        // A reader that did not read as many times as allowed cannot fail
        // because of the source.
        if (source.count() <= good)
          CHECK(ok);

        if (!ok)
          CHECK(!error.empty());

        checked++;
      }
    }

    CHECK(checked >= 24);
  }
}

TEST("pbzx: every prefix of a stream and every changed byte of the headers") {
  for (const harness::Case &entry : smallCases("pbzx", 5000, 3)) {
    ut::Context context(entry.name);

    for (size_t length = 0; length < std::min<size_t>(entry.input.size(), 300);
         length++) {
      archive::MemorySource source(entry.input.data(), length);
      std::vector<archive::PbzxChunk> chunks;
      std::string error;

      if (!archive::listPbzxChunks(source, chunks, error)) {
        CHECK(!error.empty());
        CHECK(chunks.empty());
      }
    }

    for (size_t i = 0; i < std::min<size_t>(entry.input.size(), 80); i++) {
      for (uint8_t change : Changes) {
        Bytes input = entry.input;
        input[i] ^= change;
        archive::MemorySource source(input);
        std::vector<archive::PbzxChunk> chunks;
        std::string error;

        if (archive::listPbzxChunks(source, chunks, error)) {
          for (const archive::PbzxChunk &chunk : chunks)
            CHECK(chunk.offset + chunk.storedSize <= input.size());
        } else {
          CHECK(!error.empty());
        }
      }
    }
  }
}
