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

#include "common/formats/compress/gzip.h"
#include "common/formats/compress/gzip-reference.h"

#include <algorithm>
#include <cstring>

#include "common/base/platform/platform.h"
#include "common/base/util/bytes.h"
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
    data[i] = static_cast<uint8_t>((state >> 16) % 7 == 0 ? (state >> 8)
                                                          : 'a' + (i / 13) % 5);
  }

  return data;
}

// The members of the blocks of 'data', one after the other. The blocks are
// encoded in reverse order on purpose: the bytes must not depend on it.
Bytes members(const Bytes &data, int level, size_t blockSize) {
  std::vector<Bytes> parts((data.size() + blockSize - 1) / blockSize);

  for (size_t i = parts.size(); i-- > 0;) {
    size_t pos = i * blockSize;
    size_t size = std::min(blockSize, data.size() - pos);
    std::string error;
    REQUIRE(compress::encodeGzipBlock(level, data.data() + pos, size,
                                      parts[i], error));
  }

  Bytes out;

  for (const Bytes &part : parts)
    out.insert(out.end(), part.begin(), part.end());

  return out;
}

// The input of decodeGzipStream() from memory, in pieces of a given size.
class PieceInput : public compress::GzipInput {
public:
  PieceInput(const Bytes &data, size_t piece)
      : data(data), piece(piece), pos(0) {}

  bool read(uint8_t *buffer, size_t capacity, size_t &count,
            std::string &) override {
    count = std::min(std::min(piece, capacity), data.size() - pos);
    std::copy(data.begin() + pos, data.begin() + pos + count, buffer);
    pos += count;
    return true;
  }

  const Bytes &data;
  size_t piece;
  size_t pos;
};

// The bytes of a stream in one piece, then a read that fails.
class FailAfterInput : public compress::GzipInput {
public:
  explicit FailAfterInput(const Bytes &data) : data(data), calls(0) {}

  bool read(uint8_t *buffer, size_t capacity, size_t &count,
            std::string &error) override {
    if (calls++ == 0) {
      count = std::min(capacity, data.size());
      std::copy(data.begin(), data.begin() + count, buffer);
      return true;
    }

    error = "disk on fire";
    return false;
  }

  const Bytes &data;
  int calls;
};

// Fails after some bytes.
class FailingInput : public compress::GzipInput {
public:
  bool read(uint8_t *buffer, size_t, size_t &count,
            std::string &error) override {
    if (calls++ == 0) {
      count = 5;
      std::fill(buffer, buffer + 5, 0x1f);
      buffer[1] = 0x8b;
      return true;
    }

    error = "disk on fire";
    return false;
  }

  int calls = 0;
};

class FailingSink : public compress::Sink {
public:
  bool write(const uint8_t *, size_t) override { return false; }
};

bool decode(const Bytes &input, size_t piece, Bytes &output,
            std::string &error) {
  PieceInput source(input, piece);
  compress::MemorySink sink;
  const bool ok = compress::decodeGzipStream(source, sink, error);
  output = sink.bytes;
  return ok;
}

const std::vector<std::string> ToolEnv = {"PATH=/usr/bin:/bin:/usr/sbin"};

// True if the tool exists (a process that cannot start exits with 127).
bool runTool(const std::vector<std::string> &args, ut::RunResult &result) {
  result = ut::runProcess(args, ToolEnv);
  return !(result.exitCode == 127 || result.exitCode == -1);
}

} // unnamed namespace

TEST("gzip members have a fixed header and read back with Python") {
  harness::requirePython();
  const Bytes data = sampleData(300000, 1);
  const std::string packed = ut::tmpDir() + "/data.gz";
  const std::string original = ut::tmpDir() + "/data";

  for (int level = compress::GzipMinLevel; level <= compress::GzipMaxLevel;
       level++) {
    ut::Context context("level " + std::to_string(level));
    Bytes out = members(data, level, 100000);
    REQUIRE(util::writeFile(packed, out));
    REQUIRE(util::writeFile(original, data));
    harness::runPython(
        "import gzip, sys\n"
        "plain = gzip.decompress(open(sys.argv[1], 'rb').read())\n"
        "assert plain == open(sys.argv[2], 'rb').read()\n"
        "assert open(sys.argv[1], 'rb').read().count(b'\\x1f\\x8b\\x08\\x00"
        "\\x00\\x00\\x00\\x00') >= 3\n",
        {packed, original});

    // 3 members; each starts with magic, deflate, no flags, mtime 0, XFL
    // (4 for level 1, 2 for 8 and above, else 0) and OS 255.
    const uint8_t xfl = level < 2 ? 4 : level >= 8 ? 2 : 0;
    const uint8_t header[10] = {0x1f, 0x8b, 8, 0, 0, 0, 0, 0, xfl, 0xff};
    REQUIRE(out.size() > 30);
    CHECK(std::equal(header, header + 10, out.begin()));
  }
}

TEST("gzip members read back with gzip and tar") {
  harness::requirePython();
  const std::string dir = ut::tmpDir();
  // A tar written by Python's tarfile, in blocks that cut inside entries.
  harness::runPython(
      "import io, os, random, sys, tarfile\n"
      "r = random.Random(5)\n"
      "with tarfile.open(sys.argv[1], 'w', format=tarfile.PAX_FORMAT) as t:\n"
      "    for i in range(60):\n"
      "        data = (b'line %d of the file\\n' % i) * r.randint(1, 3000)\n"
      "        info = tarfile.TarInfo('d/sub%d/file-%d' % (i % 4, i))\n"
      "        info.size = len(data)\n"
      "        t.addfile(info, io.BytesIO(data))\n",
      {dir + "/in.tar"});
  std::string tar;
  REQUIRE(ut::readFile(dir + "/in.tar", tar));
  const Bytes data(tar.begin(), tar.end());
  size_t checked = 0;

  for (int level : {1, 6, 9, 12}) {
    for (size_t block : {size_t(4096), size_t(70001), data.size()}) {
      ut::Context context("level " + std::to_string(level) + ", blocks of " +
                          std::to_string(block));
      const std::string path = dir + "/out.tar.gz";
      REQUIRE(util::writeFile(path, members(data, level, block)));
      ut::RunResult result;

      if (!runTool({"gzip", "-t", path}, result))
        return;

      CHECK_EQ(result.exitCode, 0);
      REQUIRE(runTool({"gzip", "-dc", path}, result));
      CHECK_EQ(result.exitCode, 0);
      CHECK(result.out == tar);

      if (runTool({"tar", "-tzf", path}, result)) {
        CHECK_EQ(result.exitCode, 0);
        CHECK_CONTAINS(result.out, "d/sub1/file-1\n");
        CHECK_CONTAINS(result.out, "d/sub3/file-59\n");
      }

      checked++;
    }
  }

  CHECK_EQ(checked, 12u);
}

TEST("gzip blocks give the same bytes for the same input and level") {
  const Bytes data = sampleData(200000, 2);

  for (int level = compress::GzipMinLevel; level <= compress::GzipMaxLevel;
       level++) {
    ut::Context context("level " + std::to_string(level));
    CHECK(members(data, level, 50000) == members(data, level, 50000));
  }

  // A member does not depend on the blocks before it.
  Bytes whole = members(data, 6, 50000);
  Bytes second = members(Bytes(data.begin() + 50000, data.begin() + 100000),
                         6, 50000);
  CHECK(std::search(whole.begin(), whole.end(), second.begin(),
                    second.end()) != whole.end());
}

TEST("gzip blocks: empty and tiny blocks, and invalid levels") {
  harness::requirePython();
  Bytes member;
  std::string error;

  for (size_t size : {size_t(0), size_t(1), size_t(2), size_t(31)}) {
    ut::Context context("size " + std::to_string(size));
    const Bytes data = sampleData(size, 3);
    REQUIRE(compress::encodeGzipBlock(6, data.data(), size, member, error));
    const std::string path = ut::tmpDir() + "/tiny.gz";
    REQUIRE(util::writeFile(path, member));
    harness::runPython(
        "import gzip, sys\n"
        "plain = gzip.decompress(open(sys.argv[1], 'rb').read())\n"
        "assert len(plain) == int(sys.argv[2])\n",
        {path, std::to_string(size)});

    if (size == 0)
      CHECK(member.size() < 32);
  }

  // An empty member in the middle of a stream is fine.
  Bytes a = sampleData(100, 4);
  Bytes all;
  Bytes part;
  REQUIRE(compress::encodeGzipBlock(6, a.data(), a.size(), part, error));
  all.insert(all.end(), part.begin(), part.end());
  REQUIRE(compress::encodeGzipBlock(6, nullptr, 0, part, error));
  all.insert(all.end(), part.begin(), part.end());
  REQUIRE(compress::encodeGzipBlock(6, a.data(), a.size(), part, error));
  all.insert(all.end(), part.begin(), part.end());
  const std::string path = ut::tmpDir() + "/middle.gz";
  REQUIRE(util::writeFile(path, all));
  harness::runPython(
      "import gzip, sys\n"
      "assert len(gzip.decompress(open(sys.argv[1], 'rb').read())) == 200\n",
      {path});

  for (int level : {-1, 0, 13, 100}) {
    ut::Context context("level " + std::to_string(level));
    member.assign(5, 1);
    CHECK(!compress::encodeGzipBlock(level, a.data(), a.size(), member,
                                     error));
    CHECK(member.empty());
    CHECK(!error.empty());
  }
}

TEST("gzip blocks can be encoded by several threads at once") {
  // The members are the same as those of one thread; run under the
  // sanitizers, this finds shared state.
  const Bytes data = sampleData(400000, 5);
  const Bytes expected = members(data, 9, 50000);
  Bytes outputs[8];
  platform::Thread threads[8];

  for (size_t t = 0; t < 8; t++) {
    threads[t].start([&data, &outputs, t]() {
      Bytes out;

      for (size_t pos = 0; pos < data.size(); pos += 50000) {
        Bytes part;
        std::string error;
        size_t size = std::min<size_t>(50000, data.size() - pos);

        if (!compress::encodeGzipBlock(9, data.data() + pos, size, part,
                                       error))
          return;

        out.insert(out.end(), part.begin(), part.end());
      }

      outputs[t] = out;
    });
  }

  for (size_t t = 0; t < 8; t++)
    threads[t].join();

  for (const Bytes &out : outputs)
    CHECK(out == expected);
}

// The cases are written by scripts/gen-fixtures.py: the raw deflate cases of
// the zlib tests as gzip members (levels, strategies, all lengths and
// distances, stored, fixed and dynamic blocks), members with each header
// field, and several members. The expected output is that of Python's zlib
// and gzip modules.
TEST("gzip streams agree with Python on the fixtures, in any pieces") {
  size_t checked = 0;

  for (const harness::Case &entry : harness::loadCases("inflate")) {
    if (entry.format != "gzip")
      continue;

    for (size_t piece : {size_t(65536), size_t(1), size_t(7)}) {
      if (piece < 65536 && entry.input.size() > 20000)
        continue;

      ut::Context context(entry.name + ", pieces of " +
                          std::to_string(piece));
      Bytes output;
      std::string error;
      CHECK_EQ(decode(entry.input, piece, output, error), entry.ok);

      if (entry.ok)
        CHECK(output == entry.expected);
      else
        CHECK(!error.empty());
    }

    checked++;
  }

  CHECK(checked > 40);
}

TEST("a gzip stream that is cut off fails with a reason at every length") {
  size_t checked = 0;

  for (const harness::Case &entry : harness::loadCases("inflate")) {
    if (entry.format != "gzip" || !entry.ok || entry.input.size() > 400)
      continue;

    ut::Context context(entry.name);

    for (size_t length = 0; length < entry.input.size(); length++) {
      Bytes cut(entry.input.begin(), entry.input.begin() + length);
      Bytes output;
      std::string error;
      CHECK(!decode(cut, 3, output, error));
      CHECK(!error.empty());
      checked++;
    }
  }

  CHECK(checked > 500);
}

TEST("bytes after the last member of a gzip stream are ignored") {
  Bytes member;
  std::string error;
  const Bytes data = sampleData(5000, 6);
  REQUIRE(compress::encodeGzipBlock(6, data.data(), data.size(), member,
                                    error));

  for (const char *tail : {"TAIL", "\x1f", "\x1f\x00junk", "\0\0\0\0"}) {
    ut::Context context(std::string("tail ") + tail);
    Bytes input = member;
    input.insert(input.end(), tail, tail + strlen(tail) + 1);
    Bytes output;
    CHECK(decode(input, 4096, output, error));
    CHECK(output == data);
  }
}

TEST("bytes after a single gzip member are an error") {
  const Bytes data = sampleData(5000, 6);
  Bytes member, empty;
  std::string error;
  REQUIRE(compress::encodeGzipBlock(6, data.data(), data.size(), member,
                                    error));
  REQUIRE(compress::encodeGzipBlock(6, data.data(), 0, empty, error));
  const auto join = [](Bytes a, const Bytes &b) {
    a.insert(a.end(), b.begin(), b.end());
    return a;
  };

  // The size of the data, which is also the end of the member.
  const Bytes size(member.end() - 4, member.end());
  const struct {
    Bytes input;
    bool valid;
  } cases[] = {{member, true},
               {empty, true},
               {join(member, {0}), false},
               {join(member, size), false},
               {join(member, member), false},
               {join(member, empty), false},
               {join(empty, member), false}};
  for (const auto &test : cases)
    for (size_t piece : {size_t(1), size_t(4096), size_t(65536)}) {
      PieceInput input(test.input, piece);
      compress::MemorySink sink;
      error.clear();
      CHECK_EQ(compress::decodeGzipMember(input, sink, error), test.valid);
      CHECK_EQ(error, test.valid ? "" : "data after the gzip member");
    }
}

TEST("a large gzip stream is decoded in pieces and matches the encoder") {
  // 3 MiB over blocks of 1 MiB: matches reach across the 64 KiB buffer and
  // the data is larger than the window many times.
  const Bytes data = sampleData(3u << 20, 9);

  for (int level : {1, 6, 12}) {
    ut::Context context("level " + std::to_string(level));
    const Bytes packed = members(data, level, 1u << 20);
    Bytes output;
    std::string error;
    REQUIRE(decode(packed, 65536, output, error));
    CHECK(output == data);
  }

  // Stored blocks (a member of random bytes does not compress).
  Bytes noise(300000);
  uint32_t state = 12345;

  for (uint8_t &byte : noise) {
    state = state * 1664525u + 1013904223u;
    byte = static_cast<uint8_t>(state >> 24);
  }

  Bytes output;
  std::string error;
  REQUIRE(decode(members(noise, 6, noise.size()), 1000, output, error));
  CHECK(output == noise);
}

TEST("decoding gzip reports a failing input and a failing output") {
  FailingInput input;
  compress::MemorySink sink;
  std::string error;
  CHECK(!compress::decodeGzipStream(input, sink, error));
  CHECK_EQ(error, "disk on fire");

  Bytes member;
  const Bytes data = sampleData(100, 1);
  REQUIRE(compress::encodeGzipBlock(6, data.data(), data.size(), member,
                                    error));
  PieceInput source(member, 100);
  FailingSink failing;
  error.clear();
  CHECK(!compress::decodeGzipStream(source, failing, error));
  CHECK_CONTAINS(error, "cannot write");
}

TEST("a failing read after the last member is an error, not the end") {
  Bytes member;
  std::string error;
  const Bytes data = sampleData(300, 2);
  REQUIRE(compress::encodeGzipBlock(6, data.data(), data.size(), member,
                                    error));

  // The input supplies one complete member and then fails: it is not known
  // whether another member follows.
  FailAfterInput input(member);
  compress::MemorySink sink;
  CHECK(!compress::decodeGzipStream(input, sink, error));
  CHECK_EQ(error, "disk on fire");
  CHECK(sink.bytes == data);

  // The same if the failing read happens while the trailer is still in the
  // buffered bits (the decoder looks ahead for the next member).
  Bytes two = member;
  two.insert(two.end(), member.begin(), member.end());
  FailAfterInput second(two);
  compress::MemorySink sink2;
  error.clear();
  CHECK(!compress::decodeGzipStream(second, sink2, error));
  CHECK_EQ(error, "disk on fire");
}

TEST("the reference decoder gives the bytes of the fixtures and has a limit") {
  size_t checked = 0;

  for (const harness::Case &entry : harness::loadCases("inflate")) {
    if (entry.format != "gzip" || !entry.ok)
      continue;

    ut::Context context(entry.name);
    Bytes output;
    std::string error;
    CHECK_EQ(compress::decodeGzipReference(entry.input.data(),
                                           entry.input.size(), 64u << 20,
                                           output, error),
             compress::GZIP_REFERENCE_OK);
    CHECK(output == entry.expected);
    checked++;
  }

  CHECK(checked > 40);

  // The limit is on the total, and exact.
  const Bytes data = sampleData(100000, 3);
  const Bytes packed = members(data, 6, 30000);
  Bytes output;
  std::string error;
  CHECK_EQ(compress::decodeGzipReference(packed.data(), packed.size(),
                                         data.size(), output, error),
           compress::GZIP_REFERENCE_OK);
  CHECK(output == data);
  CHECK_EQ(compress::decodeGzipReference(packed.data(), packed.size(),
                                         data.size() - 1, output, error),
           compress::GZIP_REFERENCE_TOO_LARGE);
  CHECK_EQ(compress::decodeGzipReference(packed.data(), packed.size(), 0,
                                         output, error),
           compress::GZIP_REFERENCE_TOO_LARGE);

  // Bytes that are not gzip after the members are ignored; damage and an
  // empty input are errors. (A cut-off member at the limit can be reported
  // as too large, see zlib.h.)
  Bytes tail = packed;
  tail.push_back('x');
  CHECK_EQ(compress::decodeGzipReference(tail.data(), tail.size(),
                                         data.size(), output, error),
           compress::GZIP_REFERENCE_OK);
  CHECK(output == data);
  CHECK_EQ(compress::decodeGzipReference(packed.data(), packed.size() - 3,
                                         1u << 20, output, error),
           compress::GZIP_REFERENCE_FAILED);
  CHECK(!error.empty());
  CHECK(output.empty());
  CHECK_EQ(compress::decodeGzipReference(packed.data(), 0, 100, output,
                                         error),
           compress::GZIP_REFERENCE_FAILED);
}

TEST("GzipStream writes one member with the data") {
  // Compressible and incompressible parts, with sizes around the block.
  std::vector<uint8_t> data(2 * compress::GzipBlockSize + 17);
  uint32_t seed = 1;

  for (size_t i = 0; i < data.size(); ++i) {
    seed = seed * 1103515245 + 12345;
    data[i] = i % 2000000 < 1000000 ? static_cast<uint8_t>(seed >> 24)
                                    : static_cast<uint8_t>(i % 7);
  }

  const size_t block = compress::GzipBlockSize;

  for (const size_t size : {size_t(0), size_t(1), block - 1, block, block + 1,
                            data.size()}) {
    ut::Context context(std::to_string(size));
    compress::MemorySink packed;
    compress::GzipStream stream(compress::GzipDefaultLevel, packed);
    std::string error;

    // In pieces that do not fit the blocks.
    for (size_t done = 0; done < size;) {
      const size_t piece = std::min<size_t>(size - done, 1000003);
      REQUIRE(stream.write(data.data() + done, piece));
      done += piece;
    }

    REQUIRE(stream.finish(error));
    const std::string path = ut::tmpDir() + "/stream.gz";
    const std::string expected = ut::tmpDir() + "/stream.data";
    REQUIRE(ut::writeFile(path, util::toString(packed.bytes)));
    REQUIRE(ut::writeFile(
        expected, std::string(data.begin(), data.begin() + size)));
    harness::runPython(R"(
import sys, zlib
raw = open(sys.argv[1], 'rb').read()
assert raw[:10] == bytes.fromhex('1f8b0800000000000003')
z = zlib.decompressobj(31)
assert z.decompress(raw) == open(sys.argv[2], 'rb').read()
assert z.eof and not z.unused_data
)",
                       {path, expected});
  }
}

TEST("GzipStream reports a level and an output that do not work") {
  compress::MemorySink sink;
  compress::GzipStream bad(0, sink);
  std::string error;
  CHECK(!bad.finish(error));
  CHECK(sink.bytes.empty());

  struct Failing : compress::Sink {
    bool write(const uint8_t *, size_t) override { return false; }
  } failing;
  compress::GzipStream stream(6, failing);
  CHECK(!stream.finish(error));
  CHECK_EQ(error, "cannot write the output");
}

TEST("DeflateStream writes a raw stream that decodes again") {
  std::vector<uint8_t> data(compress::GzipBlockSize + 4321);

  for (size_t i = 0; i < data.size(); ++i)
    data[i] = static_cast<uint8_t>(i * 7 + i / 1000);

  const size_t block = compress::GzipBlockSize;

  for (const int level : {0, 1, 6, 9}) {
    for (const size_t size : {size_t(0), size_t(1), block, data.size()}) {
      ut::Context context(std::to_string(level) + "/" + std::to_string(size));
      compress::MemorySink packed;
      compress::DeflateStream stream(level, packed);
      std::string error;
      REQUIRE(stream.write(data.data(), size));
      REQUIRE(stream.finish(error));
      CHECK_EQ(stream.getSize(), static_cast<uint64_t>(size));
      CHECK_EQ(stream.getCompressedSize(),
               static_cast<uint64_t>(packed.bytes.size()));
      const std::string path = ut::tmpDir() + "/raw.deflate";
      const std::string expected = ut::tmpDir() + "/raw.data";
      REQUIRE(ut::writeFile(path, util::toString(packed.bytes)));
      REQUIRE(ut::writeFile(
          expected, std::string(data.begin(), data.begin() + size)));
      harness::runPython(R"(
import sys, zlib
z = zlib.decompressobj(-15)
data = open(sys.argv[2], 'rb').read()
assert z.decompress(open(sys.argv[1], 'rb').read()) == data
assert z.eof and not z.unused_data
assert zlib.crc32(data) == int(sys.argv[3])
)",
                         {path, expected, std::to_string(stream.getCrc())});
    }
  }
}

TEST("decodeDeflateStream reads a stream that the input ends with") {
  // zlib.compressobj(9, zlib.DEFLATED, -15) of "hello hello hello\n".
  const std::vector<uint8_t> packed = {0xcb, 0x48, 0xcd, 0xc9, 0xc9, 0x57,
                                       0xc8, 0x40, 0x90, 0x5c, 0x00};
  const std::string path = ut::tmpDir() + "/deflate.bin";

  struct Memory : compress::StreamInput {
    std::vector<uint8_t> bytes;
    size_t at = 0;
    bool read(uint8_t *buffer, size_t capacity, size_t &count,
              std::string &) override {
      count = std::min<size_t>(std::min<size_t>(capacity, 3),
                               bytes.size() - at);
      std::copy(bytes.begin() + at, bytes.begin() + at + count, buffer);
      at += count;
      return true;
    }
  };

  std::string error;
  Memory good;
  good.bytes = packed;
  compress::MemorySink sink;
  REQUIRE(compress::decodeDeflateStream(good, sink, error));
  CHECK_EQ(util::toString(sink.bytes), "hello hello hello\n");

  Memory trailing;
  trailing.bytes = packed;
  trailing.bytes.push_back(0);
  compress::MemorySink other;
  CHECK(!compress::decodeDeflateStream(trailing, other, error));
  CHECK_CONTAINS(error, "after the deflate stream");

  for (size_t cut = 0; cut < packed.size(); cut++) {
    Memory shorter;
    shorter.bytes.assign(packed.begin(), packed.begin() + cut);
    compress::MemorySink ignored;
    CHECK(!compress::decodeDeflateStream(shorter, ignored, error));
  }
}
