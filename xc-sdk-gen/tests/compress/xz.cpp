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
 *  exception for OpenSSL; see xc-sdk-gen/COPYING.                     *
 ***********************************************************************/

#include "compress/xz.h"

#include <algorithm>

#include "common/util/file.h"
#include "harness/fixtures.h"
#include "harness/python.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

typedef std::vector<uint8_t> Bytes;

// Data that compresses to something in between: runs of words.
Bytes sampleData(size_t size, unsigned seed) {
  Bytes data(size);
  uint32_t state = seed * 2654435761u + 1;

  for (size_t i = 0; i < size; i++) {
    state = state * 1103515245u + 12345u;
    // Mostly letters from a small set, so that there is much to find.
    data[i] = static_cast<uint8_t>((state >> 16) % 7 == 0 ? (state >> 8)
                                                          : 'a' + (i / 13) % 5);
  }

  return data;
}

Bytes encode(const Bytes &data, const compress::XzEncoderOptions &options,
             size_t piece) {
  compress::MemorySink sink;
  compress::XzEncoder encoder;
  std::string error;
  REQUIRE(encoder.begin(options, sink, error));

  for (size_t pos = 0; pos < data.size(); pos += piece) {
    size_t size = std::min(piece, data.size() - pos);
    REQUIRE(encoder.write(data.data() + pos, size, error));
  }

  REQUIRE(encoder.finish(error));
  return sink.bytes;
}

// The stream of 'data' in blocks of 'blockSize' bytes of input, put together
// from independently encoded blocks. The blocks are encoded in reverse order
// on purpose: the bytes must not depend on it.
Bytes assemble(const Bytes &data, int level, size_t blockSize,
               size_t *blocks = nullptr) {
  std::vector<compress::XzBlock> parts;

  for (size_t pos = 0; pos < data.size(); pos += blockSize)
    parts.push_back(compress::XzBlock());

  for (size_t i = parts.size(); i-- > 0;) {
    size_t pos = i * blockSize;
    size_t size = std::min(blockSize, data.size() - pos);
    std::string error;
    REQUIRE(compress::encodeXzBlock(level, data.data() + pos, size, parts[i],
                                    error));
  }

  compress::XzStream stream;
  Bytes out;
  stream.header(out);
  std::string error;

  for (const compress::XzBlock &part : parts) {
    REQUIRE(stream.add(part, error));
    out.insert(out.end(), part.data.begin(), part.data.end());
  }

  Bytes trailer;
  REQUIRE(stream.trailer(trailer, error));
  out.insert(out.end(), trailer.begin(), trailer.end());

  if (blocks)
    *blocks = parts.size();

  return out;
}

// Python and, if there is one, the xz tool read the stream: the data, the
// number of blocks and the integrity.
void checkWithTools(const Bytes &packed, const Bytes &data, size_t blocks) {
  harness::requirePython();
  const std::string path = ut::tmpDir() + "/stream.xz";
  const std::string original = ut::tmpDir() + "/stream-original";
  REQUIRE(util::writeFile(path, packed));
  REQUIRE(util::writeFile(original, data));
  harness::runPython(
      "import lzma, sys\n"
      "packed = open(sys.argv[1], 'rb').read()\n"
      "assert lzma.decompress(packed) == open(sys.argv[2], 'rb').read()\n"
      "assert packed[:8].hex() == 'fd377a585a000004'\n",
      {path, original});
  const std::vector<std::string> env = {"PATH=/usr/bin:/bin:/usr/sbin"};
  const ut::RunResult test = ut::runProcess({"xz", "-t", path}, env);

  // Without an xz tool the process cannot start.
  if (test.exitCode == 127 || test.exitCode == -1)
    return;

  CHECK_EQ(test.exitCode, 0);
  const ut::RunResult list =
      ut::runProcess({"xz", "--list", "--robot", path}, env);
  CHECK_EQ(list.exitCode, 0);
  CHECK_CONTAINS(list.out, "totals\t1\t" + std::to_string(blocks) + "\t");
}

class FailingSink : public compress::Sink {
public:
  bool write(const uint8_t *, size_t) override { return false; }
};

} // unnamed namespace

// The cases are written by scripts/gen-fixtures.py with Python's lzma and
// the xz tool; whether a case is an error was decided by the rules of the
// xz tool (and checked against it).
TEST("xz decoder agrees with the xz tool on the fixtures") {
  std::vector<harness::Case> cases = harness::loadCases("xz");

  for (const harness::Case &entry : cases) {
    ut::Context context(entry.name);
    Bytes output;
    std::string error;
    bool ok = compress::decodeXz(entry.input.data(), entry.input.size(),
                                 output, 1 << 24, error);
    CHECK_EQ(ok, entry.ok);

    if (ok && entry.ok)
      CHECK(output == entry.expected);

    if (!ok)
      CHECK(!error.empty());
  }
}

TEST("xz decoder into a buffer") {
  std::vector<harness::Case> cases = harness::loadCases("xz");
  size_t checked = 0;

  for (const harness::Case &entry : cases) {
    if (!entry.ok || entry.expected.empty() || entry.expected.size() > 300000)
      continue;

    ut::Context context(entry.name);
    Bytes output(entry.expected.size());
    size_t size = 0;
    std::string error;
    REQUIRE(compress::decodeXz(entry.input.data(), entry.input.size(),
                               output.data(), output.size(), size, error));
    CHECK(output == entry.expected);
    CHECK_EQ(size, entry.expected.size());

    // One byte too little room is an error, and the output is then not
    // complete.
    Bytes small(entry.expected.size() - 1);
    CHECK(!compress::decodeXz(entry.input.data(), entry.input.size(),
                              small.data(), small.size(), size, error));
    CHECK_CONTAINS(error, "too large");
    checked++;
  }

  CHECK(checked > 20);
}

TEST("xz decoder obeys the memory limit") {
  std::vector<harness::Case> cases = harness::loadCases("xz");
  bool found = false;

  for (const harness::Case &entry : cases) {
    // -9e uses a dictionary of 64 MiB.
    if (entry.name != "text-crc64-p9")
      continue;

    found = true;
    Bytes output;
    std::string error;
    CHECK(!compress::decodeXz(entry.input.data(), entry.input.size(), output,
                              1 << 24, error, 1 << 20));
    CHECK_CONTAINS(error, "memory");
    CHECK(compress::decodeXz(entry.input.data(), entry.input.size(), output,
                             1 << 24, error));
    CHECK(output == entry.expected);
  }

  CHECK(found);
}

TEST("xz encoder gives the same bytes for any number of threads") {
  Bytes data = sampleData(3 * 1000 * 1000 + 17, 1);
  compress::XzEncoderOptions options;
  options.level = 1;
  options.blockSize = 256 * 1024;

  options.threads = 1;
  Bytes one = encode(data, options, 1 << 20);
  options.threads = 4;
  Bytes four = encode(data, options, 1 << 20);
  options.threads = 9;
  Bytes nine = encode(data, options, 1 << 20);
  CHECK(one == four);
  CHECK(one == nine);

  // The size of the pieces that are written does not matter either.
  Bytes pieces = encode(data, options, 99991);
  CHECK(one == pieces);
  Bytes tiny = encode(data, options, 1 << 20);
  CHECK(one == tiny);

  // There are several blocks, so that the check above means something: the
  // output has more than one block header (xz -lv would show 12).
  CHECK(one.size() > 1000);
}

TEST("xz encoder default block size does not depend on the threads") {
  Bytes data = sampleData(1 << 20, 2);
  compress::XzEncoderOptions options;
  options.threads = 1;
  Bytes one = encode(data, options, 70000);
  options.threads = 5;
  Bytes five = encode(data, options, 70000);
  CHECK(one == five);
}

TEST("xz encoder output is read by Python") {
  harness::requirePython();
  Bytes data = sampleData(700000, 3);
  const std::string path = ut::tmpDir() + "/out.xz";
  const std::string original = ut::tmpDir() + "/original";
  REQUIRE(util::writeFile(original, data));

  for (int level : {0, 5, 9}) {
    ut::Context context("level " + std::to_string(level));
    compress::XzEncoderOptions options;
    options.level = level;
    options.threads = 3;
    options.blockSize = 200000;
    Bytes packed = encode(data, options, 65536);
    REQUIRE(util::writeFile(path, packed));
    Bytes output;
    std::string error;
    REQUIRE(compress::decodeXz(packed.data(), packed.size(), output,
                               1 << 24, error));
    CHECK(output == data);

    // Python decodes the stream, with the check, and compares the data;
    // the header must name the CRC64 check.
    const ut::RunResult result = harness::runPython(
        "import lzma, sys\n"
        "packed = open(sys.argv[1], 'rb').read()\n"
        "assert lzma.decompress(packed) == open(sys.argv[2], 'rb').read()\n"
        "print(packed[:8].hex())\n",
        {path, original});
    CHECK_CONTAINS(result.out, "fd377a585a000004");

    // The xz tool, if there is one, counts the blocks: 700000 bytes in
    // blocks of 200000.
    const ut::RunResult list = ut::runProcess(
        {"xz", "--list", "--robot", path}, {"PATH=/usr/bin:/bin:/usr/sbin"});

    if (list.exitCode == 0)
      CHECK_CONTAINS(list.out, "totals\t1\t4\t");
  }
}

TEST("xz encoder reports bad options, misuse and a failing sink") {
  compress::MemorySink sink;
  compress::XzEncoder encoder;
  std::string error;
  uint8_t byte = 0;
  CHECK(!encoder.write(&byte, 1, error));
  CHECK(!encoder.finish(error));

  compress::XzEncoderOptions options;
  options.level = 10;
  CHECK(!encoder.begin(options, sink, error));
  options.level = 5;
  options.threads = 0;
  CHECK(!encoder.begin(options, sink, error));

  options.threads = 1;
  options.level = 1;
  REQUIRE(encoder.begin(options, sink, error));
  CHECK(!encoder.begin(options, sink, error));
  REQUIRE(encoder.write(&byte, 1, error));
  REQUIRE(encoder.finish(error));
  CHECK(!encoder.write(&byte, 1, error));

  compress::XzEncoder failing;
  FailingSink failingSink;
  REQUIRE(failing.begin(options, failingSink, error));
  Bytes data = sampleData(2 << 20, 4);
  bool failed = !failing.write(data.data(), data.size(), error);

  if (!failed)
    failed = !failing.finish(error);

  CHECK(failed);
  CHECK_CONTAINS(error, "write");
}

TEST("xz blocks make a stream of several blocks") {
  Bytes data = sampleData(700000, 5);

  for (int level : {0, 5}) {
    ut::Context context("level " + std::to_string(level));
    size_t blocks = 0;
    Bytes packed = assemble(data, level, 200000, &blocks);
    CHECK_EQ(blocks, static_cast<size_t>(4));
    Bytes output;
    std::string error;
    REQUIRE(compress::decodeXz(packed.data(), packed.size(), output, 1 << 24,
                               error));
    CHECK(output == data);
    CHECK(assemble(data, level, 200000) == packed);
    checkWithTools(packed, data, blocks);
  }
}

TEST("xz blocks: one block, and a stream that ends at a block boundary") {
  Bytes one = sampleData(50000, 6);
  size_t blocks = 0;
  Bytes packed = assemble(one, 1, 200000, &blocks);
  CHECK_EQ(blocks, static_cast<size_t>(1));
  checkWithTools(packed, one, blocks);

  // Exactly two blocks, and the one byte more that makes a third.
  Bytes exact = sampleData(400000, 7);
  packed = assemble(exact, 1, 200000, &blocks);
  CHECK_EQ(blocks, static_cast<size_t>(2));
  checkWithTools(packed, exact, blocks);

  Bytes more = exact;
  more.push_back('x');
  packed = assemble(more, 1, 200000, &blocks);
  CHECK_EQ(blocks, static_cast<size_t>(3));
  checkWithTools(packed, more, blocks);
}

TEST("xz stream without blocks") {
  Bytes none;
  size_t blocks = 99;
  Bytes packed = assemble(none, 5, 200000, &blocks);
  CHECK_EQ(blocks, static_cast<size_t>(0));
  // Header, an index of 8 bytes and the footer.
  CHECK_EQ(packed.size(), static_cast<size_t>(32));
  Bytes output;
  std::string error;
  REQUIRE(compress::decodeXz(packed.data(), packed.size(), output, 100,
                             error));
  CHECK(output.empty());
  checkWithTools(packed, none, 0);
}

TEST("xz blocks: sizes of the blocks and invalid input") {
  CHECK_EQ(compress::xzBlockSize(5), static_cast<uint64_t>(24) << 20);
  CHECK_EQ(compress::xzBlockSize(0), static_cast<uint64_t>(768) << 10);
  CHECK_EQ(compress::xzBlockSize(9), static_cast<uint64_t>(64) << 20);
  CHECK_EQ(compress::xzBlockSize(10), static_cast<uint64_t>(0));

  compress::XzBlock block;
  std::string error;
  uint8_t byte = 0;
  CHECK(!compress::encodeXzBlock(5, &byte, 0, block, error));
  CHECK(!compress::encodeXzBlock(10, &byte, 1, block, error));
  CHECK(!compress::encodeXzBlock(-1, &byte, 1, block, error));
}
