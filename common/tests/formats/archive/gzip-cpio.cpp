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

#include "common/formats/archive/gzip-cpio.h"

#include <algorithm>

#include "common/formats/compress/gzip.h"
#include "common/tests/harness/fixtures.h"
#include "test-framework/test.h"

namespace {

typedef std::vector<uint8_t> Bytes;

// Records the entries and their data as one string, and can stop.
class Collect : public archive::CpioHandler {
public:
  explicit Collect(size_t stopAfter) : stopAfter(stopAfter), count(0) {}

  Action entry(const archive::CpioEntry &e) override {
    if (count++ == stopAfter)
      return STOP;

    text += "\n" + e.name + " " + std::to_string(e.size) + " " +
            std::to_string(e.headerOffset) + ":";
    return READ_DATA;
  }

  bool data(const archive::CpioEntry &, const uint8_t *bytes,
            size_t size) override {
    text.append(bytes, bytes + size);
    return true;
  }

  size_t stopAfter;
  size_t count;
  std::string text;
};

// The blocks of the data as members of a gzip file.
Bytes gzipped(const Bytes &data, size_t block) {
  Bytes out;

  for (size_t pos = 0; pos < data.size() || pos == 0; pos += block) {
    Bytes member;
    std::string error;
    const size_t size = std::min(block, data.size() - pos);
    REQUIRE(compress::encodeGzipBlock(6, data.data() + pos, size, member,
                                      error));
    out.insert(out.end(), member.begin(), member.end());
  }

  return out;
}

} // unnamed namespace

// The cpio fixtures are the expectation of the cpio reader (Python reads them
// independently): the same entries must come out through gzip.
TEST("a cpio archive in a gzip stream gives the entries of the archive") {
  size_t checked = 0;

  for (const harness::Case &entry : harness::loadCases("cpio")) {
    if (!entry.ok || entry.input.size() > 100000)
      continue;

    ut::Context context(entry.name);
    Collect direct(SIZE_MAX);
    archive::CpioReader reader(direct);
    reader.start(0);
    std::string error;
    const bool directOk = reader.feed(entry.input.data(), entry.input.size(),
                                      error);

    for (size_t block : {size_t(100), size_t(4096), size_t(1) << 20}) {
      Bytes packed = gzipped(entry.input, block);
      archive::MemorySource source(packed);
      Collect through(SIZE_MAX);
      std::string gzipError;
      const bool good = archive::readGzipCpio(source, through, gzipError);

      // An archive without a trailer is an error here, not in the reader.
      CHECK_EQ(good, directOk && reader.finished());
      CHECK(through.text == direct.text);
    }

    checked++;
  }

  CHECK(checked > 5);
}

TEST("reading a cpio archive in a gzip stream can stop early") {
  const harness::Case *first = nullptr;
  std::vector<harness::Case> cases = harness::loadCases("cpio");

  for (const harness::Case &entry : cases) {
    if (entry.ok && entry.input.size() > 2000 && entry.input.size() < 100000) {
      first = &entry;
      break;
    }
  }

  REQUIRE(first != nullptr);
  Bytes packed = gzipped(first->input, 500);
  archive::MemorySource source(packed);
  Collect all(SIZE_MAX), early(1);
  std::string error;
  REQUIRE(archive::readGzipCpio(source, all, error));
  REQUIRE(archive::readGzipCpio(source, early, error));
  CHECK(early.text.size() < all.text.size());
  CHECK(all.text.compare(0, early.text.size(), early.text) == 0);

  // A checksum that is wrong is found only if the whole stream is decoded.
  packed[packed.size() - 6] ^= 1;
  archive::MemorySource damaged(packed);
  Collect again(SIZE_MAX);
  CHECK(!archive::readGzipCpio(damaged, again, error));
  CHECK_CONTAINS(error, "checksum");
}

TEST("reading a cpio archive in a gzip stream reports each kind of error") {
  Bytes noise(100, 'x');
  Collect handler(SIZE_MAX);
  std::string error;

  // Not gzip.
  archive::MemorySource notGzip(noise);
  CHECK(!archive::readGzipCpio(notGzip, handler, error));
  CHECK_CONTAINS(error, "gzip");

  // Gzip, but not cpio.
  Bytes packed = gzipped(noise, 1000);
  archive::MemorySource notCpio(packed);
  CHECK(!archive::readGzipCpio(notCpio, handler, error));
  CHECK_CONTAINS(error, "cpio");

  // Gzip of an empty cpio data: no trailer.
  packed = gzipped(Bytes(), 1000);
  archive::MemorySource empty(packed);
  CHECK(!archive::readGzipCpio(empty, handler, error));
  CHECK_CONTAINS(error, "trailer");
}
