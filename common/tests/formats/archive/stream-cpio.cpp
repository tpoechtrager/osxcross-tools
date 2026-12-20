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

#include "common/formats/archive/stream-cpio.h"

#include <algorithm>

#include "common/base/util/file.h"
#include "common/formats/compress/xz.h"
#include "common/tests/harness/fixtures.h"
#include "common/tests/harness/python.h"
#include "test-framework/files.h"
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

// The data as an xz stream of blocks of 'block' bytes.
Bytes xzOf(const Bytes &data, size_t block) {
  std::vector<compress::XzBlock> parts;
  compress::XzStream stream;
  Bytes out;
  stream.header(out);
  std::string error;

  for (size_t pos = 0; pos < data.size(); pos += block) {
    compress::XzBlock part;
    REQUIRE(compress::encodeXzBlock(1, data.data() + pos,
                                    std::min(block, data.size() - pos), part,
                                    error));
    REQUIRE(stream.add(part, error));
    out.insert(out.end(), part.data.begin(), part.data.end());
  }

  Bytes trailer;
  REQUIRE(stream.trailer(trailer, error));
  out.insert(out.end(), trailer.begin(), trailer.end());
  return out;
}

const harness::Case *firstLarge(const std::vector<harness::Case> &cases) {
  for (const harness::Case &entry : cases) {
    if (entry.ok && entry.input.size() > 2000 && entry.input.size() < 100000)
      return &entry;
  }

  return nullptr;
}

} // unnamed namespace

TEST("a cpio archive in an xz stream gives the entries of the archive") {
  size_t checked = 0;

  for (const harness::Case &entry : harness::loadCases("cpio")) {
    if (!entry.ok || entry.input.empty() || entry.input.size() > 100000)
      continue;

    ut::Context context(entry.name);
    Collect direct(SIZE_MAX);
    archive::CpioReader reader(direct);
    reader.start(0);
    std::string error;
    const bool directOk = reader.feed(entry.input.data(), entry.input.size(),
                                      error);

    for (size_t block : {size_t(100), size_t(1) << 20}) {
      const Bytes packed = xzOf(entry.input, block);
      archive::MemorySource source(packed);
      Collect through(SIZE_MAX);
      std::string xzError;
      const bool good = archive::readCpioStream(archive::CPIO_XZ, source,
                                                through, xzError);
      CHECK_EQ(good, directOk && reader.finished());
      CHECK(through.text == direct.text);
    }

    checked++;
  }

  CHECK(checked > 5);
}

TEST("reading a cpio archive in an xz stream can stop early and reports "
     "each kind of error") {
  std::vector<harness::Case> cases = harness::loadCases("cpio");
  const harness::Case *first = firstLarge(cases);
  REQUIRE(first != nullptr);
  Bytes packed = xzOf(first->input, 500);
  archive::MemorySource source(packed);
  Collect all(SIZE_MAX), early(1);
  std::string error;
  REQUIRE(archive::readCpioStream(archive::CPIO_XZ, source, all, error));
  REQUIRE(archive::readCpioStream(archive::CPIO_XZ, source, early, error));
  CHECK(early.text.size() < all.text.size());

  // Damaged data that comes after the stop is not seen.
  Bytes damaged = packed;
  damaged[damaged.size() - 20] ^= 0x40;
  archive::MemorySource damagedSource(damaged);
  Collect again(SIZE_MAX), stopped(1);
  CHECK(!archive::readCpioStream(archive::CPIO_XZ, damagedSource, again,
                                 error));
  CHECK(archive::readCpioStream(archive::CPIO_XZ, damagedSource, stopped,
                                error));

  Bytes noise(100, 'x');
  Collect handler(SIZE_MAX);
  archive::MemorySource notXz(noise);
  CHECK(!archive::readCpioStream(archive::CPIO_XZ, notXz, handler, error));
  CHECK_CONTAINS(error, "xz");
  const Bytes notCpio = xzOf(noise, 1000);
  archive::MemorySource other(notCpio);
  CHECK(!archive::readCpioStream(archive::CPIO_XZ, other, handler, error));
  CHECK_CONTAINS(error, "cpio");
  const Bytes empty = xzOf(Bytes(), 1000);
  archive::MemorySource emptySource(empty);
  CHECK(!archive::readCpioStream(archive::CPIO_XZ, emptySource, handler,
                                 error));
  CHECK_CONTAINS(error, "trailer");
}

TEST("a cpio archive in a bzip2 stream gives the entries of the archive") {
  harness::requirePython();
  std::vector<harness::Case> cases = harness::loadCases("cpio");
  const harness::Case *first = firstLarge(cases);
  REQUIRE(first != nullptr);
  const std::string path = ut::tmpDir() + "/cpio.bz2";
  const std::string original = ut::tmpDir() + "/cpio";
  REQUIRE(util::writeFile(original, first->input));
  harness::runPython(
      "import bz2, sys\n"
      "data = open(sys.argv[1], 'rb').read()\n"
      "open(sys.argv[2], 'wb').write(bz2.compress(data))\n",
      {original, path});
  Bytes packed;
  REQUIRE(util::readFile(path, packed));

  Collect direct(SIZE_MAX);
  archive::CpioReader reader(direct);
  reader.start(0);
  std::string error;
  REQUIRE(reader.feed(first->input.data(), first->input.size(), error));
  archive::MemorySource source(packed);
  Collect through(SIZE_MAX), early(1);
  REQUIRE(archive::readCpioStream(archive::CPIO_BZIP2, source, through,
                                  error));
  CHECK(through.text == direct.text);
  REQUIRE(archive::readCpioStream(archive::CPIO_BZIP2, source, early, error));
  CHECK(early.text.size() < through.text.size());

  // Cut off: the data stops before the stream does.
  const Bytes cut(packed.begin(), packed.begin() + packed.size() / 2);
  archive::MemorySource cutSource(cut);
  Collect handler(SIZE_MAX);
  CHECK(!archive::readCpioStream(archive::CPIO_BZIP2, cutSource, handler,
                                 error));
  CHECK_CONTAINS(error, "bzip2");
}
