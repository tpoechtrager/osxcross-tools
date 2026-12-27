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

#include "common/formats/compress/xz.h"

#include <algorithm>
#include <atomic>

#include "common/base/util/file.h"
#include "common/tests/harness/fixtures.h"
#include "common/tests/harness/python.h"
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

// The input of decodeXzStream() from memory, in pieces of a given size.
class PieceInput : public compress::StreamInput {
public:
  PieceInput(const Bytes &data, size_t piece)
      : data(data), piece(piece), pos(0), failAt(data.size() + 1) {}

  // The read after 'bytes' bytes fails.
  void failAfter(size_t bytes) { failAt = bytes; }

  bool read(uint8_t *buffer, size_t capacity, size_t &count,
            std::string &error) override {
    if (pos >= failAt) {
      error = "disk on fire";
      return false;
    }

    count = std::min(std::min(piece, capacity), data.size() - pos);
    std::copy(data.begin() + pos, data.begin() + pos + count, buffer);
    pos += count;
    return true;
  }

private:
  const Bytes &data;
  size_t piece;
  size_t pos;
  size_t failAt;
};

class FailingSink : public compress::Sink {
public:
  bool write(const uint8_t *, size_t) override { return false; }
};

bool decodeStream(const Bytes &input, size_t piece, Bytes &output,
                  std::string &error, bool allowLzma = false) {
  PieceInput source(input, piece);
  compress::MemorySink sink;
  error.clear();
  const bool ok =
      compress::decodeXzStream(source, sink, error, allowLzma);
  output = sink.bytes;
  return ok;
}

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

TEST("xz prefixes stop at either buffer and leave the decoder reusable") {
  const Bytes data = sampleData(100000, 42);
  const Bytes packed = assemble(data, 1, 20000);
  Bytes out(data.size());
  std::string error;
  size_t written;

  REQUIRE(compress::decodeXzPrefix(packed.data(), packed.size(), out.data(),
                                    30000, written, error));
  CHECK_EQ(written, 30000u);
  CHECK(std::equal(out.begin(), out.begin() + written, data.begin()));

  std::fill(out.begin(), out.end(), 0);
  REQUIRE(compress::decodeXzPrefix(packed.data(), packed.size() / 2,
                                    out.data(), out.size(), written, error));
  REQUIRE(written > 0 && written < data.size());
  CHECK(std::equal(out.begin(), out.begin() + written, data.begin()));
  CHECK(!compress::decodeXz(packed.data(), packed.size() / 2, out.data(),
                            out.size(), written, error));
  REQUIRE(compress::decodeXz(packed.data(), packed.size(), out.data(),
                             out.size(), written, error));
  CHECK(out == data);
}

TEST("xz decoder is correct after a failure and with other dictionary sizes") {
  // The decoder of a thread is used again for the next stream.
  const Bytes data = sampleData(200000, 5);
  const Bytes low = assemble(data, 0, 100000);
  const Bytes high = assemble(data, 9, 100000);
  Bytes damaged = high;
  damaged[damaged.size() / 2] ^= 0x55;

  const Bytes *inputs[] = {&low, &high, &damaged, &low, &damaged, &high};

  for (const Bytes *input : inputs) {
    Bytes output(data.size());
    size_t size = 0;
    std::string error;
    bool ok = compress::decodeXz(input->data(), input->size(), output.data(),
                                 output.size(), size, error);

    if (input == &damaged) {
      CHECK(!ok);
    } else {
      REQUIRE(ok);
      CHECK(output == data);
    }
  }
}

TEST("a block encoded in pieces has the bytes of lzma_block_buffer_encode") {
  // Compressible data, data that does not compress (liblzma stores it in
  // uncompressed chunks), and a mix.
  Bytes random(300000);
  uint32_t state = 12345;

  for (uint8_t &byte : random) {
    state = state * 1664525u + 1013904223u;
    byte = static_cast<uint8_t>(state >> 24);
  }

  Bytes mixed = sampleData(200000, 3);
  std::copy(random.begin(), random.begin() + 70000, mixed.begin() + 50000);

  const struct {
    const char *name;
    const Bytes *data;
  } inputs[] = {{"text", nullptr}, {"random", &random}, {"mixed", &mixed}};
  const Bytes text = sampleData(300000, 4);

  for (const auto &input : inputs) {
    const Bytes &data = input.data != nullptr ? *input.data : text;

    for (int level : {0, 3, 6}) {
      for (size_t size : {size_t(1), size_t(100), size_t(65535),
                          size_t(65536), size_t(65537), data.size()}) {
        size = std::min(size, data.size());
        ut::Context context(std::string(input.name) + " level " +
                            std::to_string(level) + " size " +
                            std::to_string(size));
        compress::XzBlock whole;
        std::string error;
        REQUIRE(compress::encodeXzBlock(level, data.data(), size, whole,
                                        error));

        for (size_t step : {size_t(1000), size_t(65536), size_t(1) << 20}) {
          compress::XzBlock pieces;
          std::atomic<uint64_t> consumed(0);
          REQUIRE(compress::encodeXzBlock(level, data.data(), size, pieces,
                                          error, &consumed, step));
          CHECK(pieces.data == whole.data);
          CHECK_EQ(pieces.unpaddedSize, whole.unpaddedSize);
          CHECK_EQ(pieces.uncompressedSize, whole.uncompressedSize);
          CHECK_EQ(consumed.load(), size);
        }
      }
    }
  }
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

TEST("the memory of an xz encoder grows with the level") {
  // About 94 MB at level 5 (xz documents 94 MiB), little at level 0.
  CHECK(compress::xzEncoderMemory(5) > (90u << 20));
  CHECK(compress::xzEncoderMemory(5) < (110u << 20));
  CHECK(compress::xzEncoderMemory(0) < (10u << 20));
  CHECK(compress::xzEncoderMemory(9) > compress::xzEncoderMemory(5));
  CHECK_EQ(compress::xzEncoderMemory(10), static_cast<uint64_t>(0));
}

TEST("xz streams agree with the xz tool on the fixtures, in any pieces") {
  size_t checked = 0;

  for (const harness::Case &entry : harness::loadCases("xz")) {
    for (size_t piece : {size_t(65536), size_t(1), size_t(13)}) {
      if (piece < 65536 && entry.input.size() > 30000)
        continue;

      ut::Context context(entry.name + ", pieces of " +
                          std::to_string(piece));
      Bytes output;
      std::string error;
      CHECK_EQ(decodeStream(entry.input, piece, output, error), entry.ok);

      if (entry.ok)
        CHECK(output == entry.expected);
      else
        CHECK(!error.empty());
    }

    checked++;
  }

  CHECK(checked > 20);
}

TEST("an xz stream that is cut off fails with a reason at every length") {
  const Bytes data = sampleData(3000, 3);
  const Bytes packed = assemble(data, 1, 1000);
  Bytes output;
  std::string error;

  for (size_t length = 0; length < packed.size(); length++) {
    ut::Context context("cut to " + std::to_string(length));
    const Bytes cut(packed.begin(), packed.begin() + length);
    CHECK(!decodeStream(cut, 5, output, error));
    CHECK(!error.empty());
  }

  CHECK(decodeStream(packed, 5, output, error));
  CHECK(output == data);
}

TEST("xz streams: concatenated and padded streams, garbage, limits") {
  const Bytes a = sampleData(1000, 1);
  const Bytes b = sampleData(2000, 2);
  Bytes both = assemble(a, 1, 1000);
  both.insert(both.end(), 4, 0);
  const Bytes second = assemble(b, 1, 1000);
  both.insert(both.end(), second.begin(), second.end());
  Bytes expected = a;
  expected.insert(expected.end(), b.begin(), b.end());
  Bytes output;
  std::string error;
  REQUIRE(decodeStream(both, 64, output, error));
  CHECK(output == expected);

  // Anything but padding after the last stream is an error.
  Bytes garbage = assemble(a, 1, 1000);
  garbage.insert(garbage.end(), {'T', 'A', 'I', 'L'});
  CHECK(!decodeStream(garbage, 64, output, error));

  // An empty input is not a stream.
  CHECK(!decodeStream(Bytes(), 64, output, error));

  // The memory limit of the stream.
  const Bytes big = assemble(sampleData(5000, 4), 9, 5000);
  PieceInput source(big, 100);
  compress::MemorySink sink;
  CHECK(!compress::decodeXzStream(source, sink, error, false, 1 << 20));
  CHECK_CONTAINS(error, "memory");
}

TEST("xz streams: a .lzma file is read only on request") {
  // lzma.compress(b"hello hello hello", format=lzma.FORMAT_ALONE) of Python.
  const uint8_t alone[] = {0x5d, 0x00, 0x00, 0x80, 0x00, 0xff, 0xff, 0xff,
                           0xff, 0xff, 0xff, 0xff, 0xff, 0x00, 0x34, 0x19,
                           0x49, 0xee, 0x8d, 0xe9, 0x4f, 0x7f, 0x35, 0xc5,
                           0xa3, 0xff, 0xff, 0x78, 0xa4, 0x00, 0x00};
  const Bytes packed(alone, alone + sizeof(alone));
  Bytes output;
  std::string error;
  CHECK(!decodeStream(packed, 7, output, error));
  CHECK_CONTAINS(error, "not an xz stream");
  REQUIRE(decodeStream(packed, 7, output, error, true));
  const std::string text = "hello hello hello";
  CHECK(output == Bytes(text.begin(), text.end()));

  // The xz format is read as well.
  const Bytes data = sampleData(500, 8);
  REQUIRE(decodeStream(assemble(data, 1, 500), 7, output, error, true));
  CHECK(output == data);
}

TEST("xz streams report a failing input and a failing output") {
  const Bytes data = sampleData(5000, 9);
  const Bytes packed = assemble(data, 1, 5000);
  PieceInput input(packed, 10);
  input.failAfter(30);
  compress::MemorySink sink;
  std::string error;
  CHECK(!compress::decodeXzStream(input, sink, error));
  CHECK_EQ(error, "disk on fire");

  PieceInput source(packed, 4096);
  FailingSink failing;
  error.clear();
  CHECK(!compress::decodeXzStream(source, failing, error));
  CHECK_CONTAINS(error, "cannot write");
}

TEST("a large xz stream is decoded in pieces") {
  const Bytes data = sampleData(3u << 20, 11);
  const Bytes packed = assemble(data, 1, 1u << 20);
  Bytes output;
  std::string error;
  REQUIRE(decodeStream(packed, 65536, output, error));
  CHECK(output == data);
}

// Python's lzma module reads the stream.
TEST("xz encodes a buffer as one stream") {
  const Bytes data = sampleData(300000, 7);
  Bytes stream;
  std::string error;
  REQUIRE(compress::encodeXz(5, data.data(), data.size(), stream, error));
  const std::string path = ut::tmpDir() + "/stream.xz";
  REQUIRE(platform::writeFile(path, stream));
  const std::string out = ut::tmpDir() + "/data";
  harness::runPython("import lzma, sys\n"
                     "open(sys.argv[2], 'wb').write("
                     "lzma.decompress(open(sys.argv[1], 'rb').read(), "
                     "format=lzma.FORMAT_XZ))\n",
                     {path, out});
  CHECK(harness::loadFile(out) == data);
  CHECK(!compress::encodeXz(5, data.data(), 0, stream, error));
}
