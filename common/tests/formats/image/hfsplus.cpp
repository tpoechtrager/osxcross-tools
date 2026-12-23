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

#include "common/formats/image/hfsplus.h"

#include <algorithm>
#include <cstdio>
#include <atomic>
#include <cstring>

#include "common/base/platform/platform.h"
#include "common/crypto/builtin/sha.h"
#include "common/formats/compress/lzfse.h"
#include "common/tests/harness/fixtures.h"
#include "test-framework/test.h"

typedef std::vector<uint8_t> Bytes;

namespace {

std::string hex(const uint8_t *digest, size_t size) {
  static const char Digits[] = "0123456789abcdef";
  std::string out;

  for (size_t i = 0; i < size; i++) {
    out += Digits[digest[i] >> 4];
    out += Digits[digest[i] & 15];
  }

  return out;
}

// Reads the content in pieces of 'piece' bytes and returns the SHA-1, or
// "ERROR" if a read fails.
std::string contentHash(const image::HfsVolume &volume,
                        const image::HfsEntry &entry, size_t piece) {
  crypto::builtin::Sha1 sha;
  Bytes buffer(piece);

  for (uint64_t pos = 0; pos < entry.size;) {
    const size_t part = static_cast<size_t>(
        std::min<uint64_t>(piece, entry.size - pos));
    std::string error;

    if (!volume.readFile(entry, pos, buffer.data(), part, error))
      return "ERROR";

    sha.update(buffer.data(), part);
    pos += part;
  }

  uint8_t digest[crypto::builtin::Sha1::DigestSize];
  sha.finish(digest);
  return hex(digest, sizeof(digest));
}

// The expected listing of a case. The files of the LZFSE kinds (zip/lzfse-*)
// cannot be read without the LZFSE library, so their line ends with ERROR.
std::string expectedListing(const harness::Case &entry) {
  const std::string text(entry.expected.begin(), entry.expected.end());

  if (compress::lzfseAvailable())
    return text;

  std::string result;
  size_t at = 0;

  while (at < text.size()) {
    size_t end = text.find('\n', at);
    end = end == std::string::npos ? text.size() : end + 1;
    std::string line = text.substr(at, end - at);

    if (line.compare(0, 9, "zip/lzfse") == 0)
      line = line.substr(0, line.rfind('\t', line.size() - 2) + 1) + "ERROR\n";

    result += line;
    at = end;
  }

  return result;
}

// The lines of the expected files: see scripts/fixtures/hfsplus.py.
class Lister : public image::HfsVisitor {
public:
  explicit Lister(const image::HfsVolume &volume, size_t piece = 1 << 20)
      : volume(volume), piece(piece) {}

  Action entry(const image::HfsEntry &e) override {
    static const char *const Types[] = {"file", "dir", "symlink", "other"};
    static const char *const Storage[] = {"plain", "decmpfs-attr",
                                          "decmpfs-rsrc", "unsupported"};
    std::string extra;
    std::string error;

    if (e.type == image::HfsEntry::SYMLINK) {
      if (!volume.readLink(e, extra, error))
        extra = "ERROR";
    } else if (e.type == image::HfsEntry::FILE) {
      extra = contentHash(volume, e, piece);
    }

    char line[96];
    snprintf(line, sizeof(line), "\t%s\t%o\t%u\t%u\t%lld\t%llu\t%llu\t%s\t",
             Types[e.type], e.mode, e.uid, e.gid,
             static_cast<long long>(e.mtime),
             static_cast<unsigned long long>(e.size),
             static_cast<unsigned long long>(e.linkInode),
             Storage[e.storage]);
    text += e.path + line + extra + "\n";
    return CONTINUE;
  }

  const image::HfsVolume &volume;
  size_t piece;
  std::string text;
};

} // unnamed namespace

// The volumes are written by scripts/fixtures/hfsplus.py from a model of the
// files; the expected listing is the model's, and 7z reads the volumes too.
TEST("hfsplus lists the files of the fixtures and reads their content") {
  std::vector<harness::Case> cases = harness::loadCases("hfsplus");
  CHECK(cases.size() >= 4);

  for (const harness::Case &entry : cases) {
    if (!entry.ok)
      continue;

    ut::Context context(entry.name);
    archive::MemorySource source(entry.input);
    image::HfsVolume volume;
    std::string error;
    REQUIRE(volume.open(source, error));
    CHECK_EQ(volume.volumeName(), "Fixture");
    CHECK_EQ(volume.isCaseSensitive(), entry.name == "hfsx");
    CHECK_EQ(volume.blockSize(), 4096u);
    Lister lister(volume);
    REQUIRE(volume.walk(lister, error));
    CHECK_EQ(lister.text, expectedListing(entry));
  }
}

TEST("hfsplus reads the same bytes in pieces of any size") {
  std::vector<harness::Case> cases = harness::loadCases("hfsplus");

  for (const harness::Case &entry : cases) {
    if (entry.name != "hfsplus")
      continue;

    archive::MemorySource source(entry.input);
    image::HfsVolume volume;
    std::string error;
    REQUIRE(volume.open(source, error));

    // The listing has the SHA-1 of the whole content, so pieces that cut the
    // blocks of the file system and the 64 KiB blocks of the compressed files
    // in other places must give the same.
    for (size_t piece : {size_t(1000), size_t(4097), size_t(65537)}) {
      ut::Context context("pieces of " + std::to_string(piece));
      Lister lister(volume, piece);
      REQUIRE(volume.walk(lister, error));
      CHECK_EQ(lister.text, expectedListing(entry));
    }
  }
}

TEST("hfsplus refuses reads that do not fit and links that are not links") {
  std::vector<harness::Case> cases = harness::loadCases("hfsplus");

  for (const harness::Case &entry : cases) {
    if (entry.name != "hfsplus")
      continue;

    archive::MemorySource source(entry.input);
    image::HfsVolume volume;
    std::string error;
    REQUIRE(volume.open(source, error));

    struct Check : public image::HfsVisitor {
      explicit Check(image::HfsVolume &volume) : volume(volume) {}

      Action entry(const image::HfsEntry &e) override {
        std::string error;
        uint8_t byte;

        if (e.type == image::HfsEntry::FILE && e.path == "docs/readme.txt") {
          CHECK(!volume.readFile(e, e.size, &byte, 1, error));
          CHECK(!volume.readFile(e, e.size + 1, &byte, 0, error));
          CHECK(volume.readFile(e, e.size, &byte, 0, error));
          CHECK(volume.readFile(e, e.size - 1, &byte, 1, error));
          CHECK_EQ(byte, static_cast<uint8_t>('\n'));
          std::string target;
          CHECK(!volume.readLink(e, target, error));
          seen++;
        }

        if (e.path == "zip/type14") {
          CHECK(!volume.readFile(e, 0, &byte, 1, error));
          CHECK_CONTAINS(error, "type 14");
          seen++;
        }

        if (e.path == "zip/lzfse-attr" && !compress::lzfseAvailable()) {
          CHECK(!volume.readFile(e, 0, &byte, 1, error));
          CHECK_CONTAINS(error, "LZFSE=1");
          seen++;
        }

        if (e.path == "bin/link") {
          std::string target;
          CHECK(volume.readLink(e, target, error));
          CHECK_EQ(target, "tool");
          seen++;
        }

        return CONTINUE;
      }

      image::HfsVolume &volume;
      int seen = 0;
    } check(volume);

    REQUIRE(volume.walk(check, error));
    CHECK_EQ(check.seen, compress::lzfseAvailable() ? 3 : 4);
  }
}

TEST("hfsplus walk can skip a directory and stop") {
  std::vector<harness::Case> cases = harness::loadCases("hfsplus");

  for (const harness::Case &entry : cases) {
    if (entry.name != "hfsplus")
      continue;

    archive::MemorySource source(entry.input);
    image::HfsVolume volume;
    std::string error;
    REQUIRE(volume.open(source, error));

    struct Collect : public image::HfsVisitor {
      Action entry(const image::HfsEntry &e) override {
        paths.push_back(e.path);

        if (e.path == "many")
          return SKIP;

        return e.path == "zip/attr" ? STOP : CONTINUE;
      }

      std::vector<std::string> paths;
    } collect;

    REQUIRE(volume.walk(collect, error));
    CHECK(std::find(collect.paths.begin(), collect.paths.end(), "many") !=
          collect.paths.end());
    CHECK(std::find(collect.paths.begin(), collect.paths.end(),
                    "many/file-000") == collect.paths.end());
    CHECK_EQ(collect.paths.back(), "zip/attr");
  }
}

TEST("hfsplus refuses directory hard links that cannot be listed") {
  int seen = 0;

  for (const harness::Case &entry : harness::loadCases("hfsplus")) {
    const bool missing = entry.name == "directory-link-missing";

    if (!missing && entry.name != "directory-link-cycle")
      continue;

    ut::Context context(entry.name);
    archive::MemorySource source(entry.input);
    image::HfsVolume volume;
    std::string error;
    REQUIRE(volume.open(source, error));
    Lister lister(volume);
    CHECK(!volume.walk(lister, error));
    CHECK_EQ(error, missing ? "'zz': the directory of a directory hard link "
                              "is missing"
                            : "the catalog has a directory that contains "
                              "itself: 'zz/self'");
    seen++;
  }

  CHECK_EQ(seen, 2);
}

TEST("hfsplus limits the entries below directory hard links") {
  int seen = 0;

  for (const harness::Case &entry : harness::loadCases("hfsplus")) {
    if (entry.name != "directory-links")
      continue;

    archive::MemorySource source(entry.input);
    image::HfsVolume volume;
    std::string error;
    REQUIRE(volume.open(source, error));
    // Two links of a directory with 5 entries, those of its own link
    // included. The count starts again with each walk.
    Lister first(volume);
    CHECK(volume.walk(first, error, 10));
    Lister second(volume);
    CHECK(volume.walk(second, error, 10));
    Lister third(volume);
    CHECK(!volume.walk(third, error, 9));
    CHECK_CONTAINS(error, "more than 9 entries");
    seen++;
  }

  CHECK_EQ(seen, 1);
}

TEST("hfsplus checks compressed block tables on partial reads") {
  for (const harness::Case &fixture : harness::loadCases("hfsplus")) {
    if (fixture.name != "hfsplus")
      continue;

    // Use the first allocation block for a synthetic resource fork.
    Bytes bytes = fixture.input;
    archive::MemorySource source(bytes);
    image::HfsVolume volume;
    std::string error;
    REQUIRE(volume.open(source, error));
    image::HfsEntry file;
    file.storage = image::HfsEntry::COMPRESSED_RSRC;
    file.rsrcExtents.push_back(image::HfsExtent{0, 1});
    uint8_t out;

    for (unsigned type : {8u, 12u}) {
      file.compression = type;
      file.size = UINT64_MAX;
      file.rsrcSize = 12;
      std::fill(bytes.begin(), bytes.begin() + 12, 0);
      bytes[0] = 4;
      CHECK(!volume.readFile(file, 0, &out, 1, error));
      CHECK_CONTAINS(error, "block table");

      file.size = 65537;
      bytes[0] = 12;
      file.rsrcSize = 8;
      CHECK(!volume.readFile(file, 0, &out, 1, error));
      CHECK_CONTAINS(error, "block table");

      file.rsrcSize = 16;
      bytes[8] = 16;
      for (uint8_t start : {8, 16, 17}) {
        bytes[4] = start;
        CHECK(!volume.readFile(file, 65536, &out, 1, error));
        CHECK_EQ(error, "invalid compressed block");
      }

      bytes[4] = 12;
      bytes[8] = 17;
      CHECK(!volume.readFile(file, 65536, &out, 1, error));
      CHECK_EQ(error, "invalid compressed block");
    }
    return;
  }
  REQUIRE(false);
}

TEST("hfsplus survives damaged volumes") {
  std::vector<harness::Case> cases = harness::loadCases("hfsplus");

  for (const harness::Case &entry : cases) {
    if (entry.name != "hfsplus" && entry.name != "hfsx" &&
        entry.name != "directory-links")
      continue;

    uint32_t state = 4711;
    size_t opened = 0;
    size_t failed = 0;

    // The volume header and the trees are in the first 48 blocks.
    for (int round = 0; round < 400; round++) {
      Bytes volume = entry.input;

      for (int change = 0; change < 3; change++) {
        state = state * 1103515245u + 12345u;
        const size_t at = (state >> 4) % (48 * 4096);
        state = state * 1103515245u + 12345u;
        volume[at] = static_cast<uint8_t>(state >> 8);
      }

      archive::MemorySource source(volume);
      image::HfsVolume hfs;
      std::string error;

      if (!hfs.open(source, error)) {
        failed++;
        continue;
      }

      opened++;

      // Lists the entries and reads the start of each file.
      struct Reader : public image::HfsVisitor {
        explicit Reader(image::HfsVolume &volume) : volume(volume) {}

        Action entry(const image::HfsEntry &e) override {
          uint8_t buffer[512];
          std::string error;
          std::string target;

          if (e.type == image::HfsEntry::FILE && e.size > 0)
            volume.readFile(e, 0, buffer,
                            static_cast<size_t>(std::min<uint64_t>(
                                sizeof(buffer), e.size)), error);
          else if (e.type == image::HfsEntry::SYMLINK)
            volume.readLink(e, target, error);

          return CONTINUE;
        }

        image::HfsVolume &volume;
      } reader(hfs);

      if (!hfs.walk(reader, error))
        failed++;
    }

    // Most changes hit unused space or data that does not matter.
    CHECK(opened > 100);
    CHECK(failed > 0);
  }
}

TEST("hfsplus refuses what is not an HFS+ volume") {
  Bytes none(8192, 0);
  archive::MemorySource source(none);
  image::HfsVolume volume;
  std::string error;
  CHECK(!volume.open(source, error));
  CHECK(!error.empty());

  Bytes tiny(100, 0);
  archive::MemorySource small(tiny);
  CHECK(!volume.open(small, error));
}

TEST("hfsplus content can be read by several threads at once") {
  std::vector<harness::Case> cases = harness::loadCases("hfsplus");

  for (const harness::Case &entry : cases) {
    if (entry.name != "hfsplus")
      continue;

    archive::MemorySource source(entry.input);
    image::HfsVolume volume;
    std::string error;
    REQUIRE(volume.open(source, error));

    // The entries of the volume with their expected hash, from the listing.
    struct Collect : public image::HfsVisitor {
      Action entry(const image::HfsEntry &e) override {
        if (e.type == image::HfsEntry::FILE)
          entries.push_back(e);

        return CONTINUE;
      }

      std::vector<image::HfsEntry> entries;
    } collect;

    REQUIRE(volume.walk(collect, error));
    CHECK(collect.entries.size() > 100);
    std::atomic<int> failures(0);
    std::atomic<size_t> next(0);
    platform::Thread threads[4];

    for (int t = 0; t < 4; t++) {
      threads[t].start([&]() {
        for (;;) {
          const size_t i = next++;

          if (i >= collect.entries.size())
            return;

          const image::HfsEntry &e = collect.entries[i];

          // The path is the first column of its line in the listing.
          const std::string text = expectedListing(entry);
          const size_t at = text.find("\n" + e.path + "\t");
          const size_t from = at == std::string::npos
                                  ? text.find(e.path + "\t") : at + 1;
          const size_t end = text.find('\n', from);
          const std::string line = text.substr(from, end - from);
          const std::string expected = line.substr(line.rfind('\t') + 1);
          const std::string got = contentHash(volume, e, 3000);

          if (expected != got && expected != "ERROR")
            failures++;
        }
      });
    }

    for (int t = 0; t < 4; t++)
      threads[t].join();

    CHECK_EQ(failures.load(), 0);
  }
}

// Through the common interface: the volume in an HFS wrapper has its forks
// behind the wrapper, so it must give the same bytes as the plain volume.
TEST("hfsplus reads resource forks through the volume interface") {
  struct Collect : public image::VolumeVisitor {
    Action entry(const image::VolumeEntry &e) override {
      if (e.storage == image::VolumeEntry::COMPRESSED_RSRC)
        entries.push_back(e);

      return CONTINUE;
    }

    std::vector<image::VolumeEntry> entries;
  };

  std::vector<Bytes> forks[2];

  for (const harness::Case &fixture : harness::loadCases("hfsplus")) {
    const bool wrapped = fixture.name == "hfsplus-wrapper";

    if (!wrapped && fixture.name != "hfsplus")
      continue;

    ut::Context context(fixture.name);
    archive::MemorySource source(fixture.input);
    image::HfsVolume hfs;
    std::string error;
    REQUIRE(hfs.open(source, error));
    image::Volume &volume = hfs;
    CHECK_EQ(volume.volumeName(), "Fixture");
    Collect collect;
    REQUIRE(volume.walk(collect, error));

    for (const image::VolumeEntry &e : collect.entries) {
      ut::Context entryContext(e.path);
      Bytes fork(static_cast<size_t>(e.rsrcSize));
      REQUIRE(fork.size() > 4);
      REQUIRE(volume.readResourceFork(e, 0, fork.data(), fork.size(), error));

      // The header of the resource fork of type 4, and the block table of
      // types 8 and 12, which starts with its own size.
      if (e.compression == 4) {
        CHECK(fork[0] == 0 && fork[1] == 0 && fork[2] == 1 && fork[3] == 0);
      } else {
        const uint32_t tableSize = static_cast<uint32_t>(
            (e.size / 65536 + (e.size % 65536 != 0) + 1) * 4);
        CHECK_EQ(fork[0] | fork[1] << 8 | fork[2] << 16, tableSize);
      }

      uint8_t last;
      REQUIRE(volume.readResourceFork(e, e.rsrcSize - 1, &last, 1, error));
      CHECK_EQ(last, fork.back());
      CHECK(!volume.readResourceFork(e, e.rsrcSize, &last, 1, error));
      forks[wrapped].push_back(fork);
    }
  }

  CHECK(forks[0].size() >= 5);
  CHECK(forks[0] == forks[1]);
}
