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
 *  exception for OpenSSL; see xc-unpack/COPYING.                      *
 ***********************************************************************/

#include <cstdlib>
#include <string>
#include <vector>

#include "common/formats/compress/lzfse.h"
#include "common/tests/harness/known-archives.h"
#include "harness/run.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

using harness::Result;
using harness::runTool;

std::string in(const std::string &name) {
  return harness::dataFile(name + ".in");
}

// Whether the file system of the temporary directory takes "a" for "A".
bool ignoresCase() {
  REQUIRE(ut::writeFile(ut::tmpDir() + "/case-probe", ""));
  return ut::pathExists(ut::tmpDir() + "/CASE-PROBE");
}

// The cases that have a listing, and what "ls -s" gives.
const char *const Listed[] = {
    "cpio-odc",        "cpio-newc",     "cpio-crc",       "gzip-cpio",
    "xz-cpio",         "bzip2-cpio",    "xz-cpio-odc",
    "pbzx",            "pbzx-odc",      "pbzx-raw",       "pbzx-one-chunk",
    "pbzx-split-odc-raw", "pbzx-split-odc-xz", "pbzx-split-newc-xz",
    "pbzz-split-odc",  "pbzx-split-aar-raw", "pbzz-split-aar",
    "cpio-odc-links",  "cpio-newc-links", "gzip-cpio-links",
    "xz-cpio-links",   "bzip2-cpio-links",
    "pkg-flat",        "pkg-flat-xz-plain", "pkg-flat-pbzx-bzip2",
    "pkg-product",     "pkg-large",     "pkg-opaque",    "pkg-empty-payload",
    "cpio-newc-links3", "aar",          "aea", "aea-zlib",
    "xar",             "xar-signed",    "xar-hardlinks",  "xar-bad-member",
    "xar-compressed",  "xar-encodings", "xar-compressed-nosum",
    "xip",             "xip-one-chunk",
    "udif",            "udif-full",     "udif-lzma",      "macbinary",
    "udif-dirlinks",   "apfs-raw",      "udif-apfs",      "apfs-sealed"};

// The path of a line of a .cat file, which has \xNN and \\ for control
// characters and backslashes.
std::string unescape(const std::string &text) {
  std::string result;

  for (size_t i = 0; i < text.size(); i++) {
    if (text[i] == '\\' && i + 1 < text.size() && text[i + 1] == '\\') {
      result += '\\';
      i++;
    } else if (text[i] == '\\' && i + 3 < text.size() + 0 &&
               text[i + 1] == 'x') {
      result += static_cast<char>(strtol(text.substr(i + 2, 2).c_str(),
                                         nullptr, 16));
      i += 3;
    } else {
      result += text[i];
    }
  }

  return result;
}

// A line of the expectation of an HFS+ listing ends with "ERROR" where the
// tool writes the reason.
bool sameLine(const std::string &want, const std::string &got) {
  const std::string error = "\tERROR";

  if (want.size() >= error.size() &&
      want.compare(want.size() - error.size(), error.size(), error) == 0)
    return got.compare(0, want.size(), want) == 0;

  return want == got;
}

// Without the LZFSE library the files of the listing that are LZFSE
// compressed cannot be read, so their hash is an error.
std::string withoutLzfse(const std::string &line) {
  if (compress::lzfseAvailable() || line.compare(0, 9, "zip/lzfse") != 0)
    return line;

  return line.substr(0, line.rfind('\t') + 1) + "ERROR";
}

void checkListing(const std::string &name, const std::vector<std::string> &args,
                  const std::string &expectation, int status) {
  ut::Context context(name);
  Result result = runTool(args);
  CHECK_EQ(result.status, status);
  std::vector<std::string> want =
      harness::splitLines(harness::readData(name + "." + expectation));

  if (expectation == "lss")
    for (std::string &line : want)
      line = withoutLzfse(line);

  const std::vector<std::string> got = harness::splitLines(result.out);
  REQUIRE(want.size() == got.size());

  for (size_t i = 0; i < want.size(); i++) {
    if (!sameLine(want[i], got[i]))
      CHECK_EQ(got[i], want[i]);
  }
}

} // unnamed namespace

TEST("--version writes the build to the standard output") {
  const Result result = runTool({"--version"});
  CHECK_EQ(result.status, 0);
  CHECK_EQ(result.out, "OSXCross xc-unpack unknown commit (built unknown)\n");
  CHECK_EQ(result.err, "");
}

TEST("ls lists the entries of every format") {
  for (const char *name : Listed)
    checkListing(name, {"ls", in(name)}, "ls", 0);
}

TEST("ls keeps the header sizes where the data of a link is not known") {
  // Several links of a newc archive have data, so it is not known which data
  // the link without data gets.
  checkListing("cpio-newc-links-ambiguous",
               {"ls", in("cpio-newc-links-ambiguous")}, "ls", 0);
  checkListing("cpio-newc-links-ambiguous",
               {"ls", in("cpio-newc-links-ambiguous"), "-s"}, "lss", 0);
}

TEST("ls -s adds the SHA-1 of the content") {
  for (const char *name : Listed) {
    // A volume with a compression type that is not supported has entries
    // that cannot be read.
    const int status = std::string(name) == "udif-full" ? 2 : 0;
    checkListing(name, {"ls", in(name), "-s"}, "lss", status);
  }
}

TEST("ls -s hashes the decoded content of compressed XAR members") {
  // The hash is that of the content, not of the stored bytes, and a member
  // that does not decode is marked and gives exit status 2.
  Result result = runTool({"ls", in("xar-bad-size"), "-s"});
  CHECK_EQ(result.status, 2);
  CHECK_CONTAINS(result.out, "ERROR 'd/a.txt' decodes to");
  CHECK_CONTAINS(result.err, "marked ERROR");
  // The other members have their hashes.
  CHECK_CONTAINS(result.out, "big.bin\tfile");
  Result unknown = runTool({"ls", in("xar-unknown-encoding"), "-s"});
  CHECK_EQ(unknown.status, 2);
  CHECK_CONTAINS(unknown.out, "ERROR 'd/a.txt' has the unknown encoding");
}

TEST("ls --raw writes names as they are, and escapes them otherwise") {
  Result escaped = runTool({"ls", in("cpio-newc")});
  CHECK_CONTAINS(escaped.out, "d/tab\\x09name\t");
  CHECK_CONTAINS(escaped.out, "d/back\\\\slash\t");
  Result raw = runTool({"ls", "--raw", in("cpio-newc")});
  CHECK_CONTAINS(raw.out, "d/tab\tname\t");
  CHECK_CONTAINS(raw.out, "d/back\\slash\t");
}

TEST("cat writes one entry of every format") {
  for (const char *name : Listed) {
    const std::vector<std::string> lines =
        harness::splitLines(harness::readData(std::string(name) + ".cat"));
    REQUIRE(!lines.empty());

    for (const std::string &line : lines) {
      std::vector<std::string> f = harness::splitTabs(line);
      REQUIRE(f.size() >= 2);
      f[0] = unescape(f[0]);
      ut::Context context(std::string(name) + " " + f[0]);

      if (std::string(name) == "xar-bad-member" && f[0] == "d/a.txt") {
        // The checksum of the member is wrong: nothing is written.
        Result bad = runTool({"cat", in(name), f[0]});
        CHECK_EQ(bad.status, 1);
        CHECK(bad.out.empty());
        CHECK_CONTAINS(bad.err, "does not match");
        Result skipped = runTool({"cat", "--no-verify", in(name), f[0]});
        CHECK_EQ(skipped.status, 0);
        CHECK_EQ(harness::sha256Hex(skipped.out), f[3]);
        continue;
      }

      Result result = runTool({"cat", in(name), f[0]});

      if (f[0].compare(0, 9, "zip/lzfse") == 0 &&
          !compress::lzfseAvailable()) {
        // A file of LZFSE data is not supported without the library.
        CHECK_EQ(result.status, 4);
        CHECK_CONTAINS(result.err, "LZFSE=1");
        continue;
      }

      if (f[1] == "dir") {
        CHECK_EQ(result.status, 1);
        CHECK(result.out.empty());
        CHECK_CONTAINS(result.err, "is a directory");
      } else if (f[1] == "symlink") {
        CHECK_EQ(result.status, 0);
        CHECK_EQ(result.out, f[2] + "\n");
      } else if (f[1] == "sha1") {
        CHECK_EQ(result.status, 0);
        CHECK_EQ(harness::sha1Hex(result.out), f[2]);
      } else {
        CHECK_EQ(result.status, 0);
        CHECK_EQ(std::to_string(result.out.size()), f[2]);
        CHECK_EQ(harness::sha256Hex(result.out), f[3]);
      }
    }
  }
}

TEST("cat finds an entry with or without a leading ./") {
  Result plain = runTool({"cat", in("cpio-newc"), "d/a.txt"});
  Result dotted = runTool({"cat", in("cpio-newc"), "./d/a.txt"});
  Result slashed = runTool({"cat", in("cpio-newc"), "d/a.txt/"});
  CHECK_EQ(plain.status, 0);
  CHECK(!plain.out.empty());
  CHECK_EQ(dotted.out, plain.out);
  CHECK_EQ(slashed.out, plain.out);
  Result missing = runTool({"cat", in("cpio-newc"), "d/none"});
  CHECK_EQ(missing.status, 1);
  CHECK_CONTAINS(missing.err, "no such entry");
}

TEST("cat reads a hard link without data from the link that has it") {
  // In the new format the first link has no data.
  const std::string data = harness::readData("cpio-newc-links.in");
  Result first = runTool({"cat", in("cpio-newc-links"), "one"});
  Result last = runTool({"cat", in("cpio-newc-links"), "two"});
  CHECK_EQ(first.status, 0);
  CHECK_EQ(first.out.size(), 500u);
  CHECK_EQ(first.out, last.out);
}

TEST("cat gives a link without data the data of its file, like x") {
  // The archives of the "x" tests: a is the link with data in the .xip and
  // cpio ones, b in the Apple Archive ones with "middle".
  struct Row {
    const char *name, *link, *carrier;
  };
  const Row rows[] = {
      {"x-xip-links", "b", "a"},
      {"x-xip-links", "c", "a"},
      {"x-xip-links-chunk-border", "c", "a"},
      {"x-cpio-odc-canary", "c", "a"},
      {"x-pbzx-odc-links", "c", "a"},
      {"x-aar-links-first", "b", "a"},
      {"x-aar-links-first-pbzz", "c", "a"},
      {"x-aar-links-first-aea", "c", "a"},
      {"x-aar-links-middle", "a", "b"},
      {"x-aar-links-middle", "c", "b"},
      {"x-aar-links-middle-pbzz", "a", "b"},
      {"x-aar-links-middle-aea", "c", "b"},
      {"x-aar-links-big", "c", "a"},
  };

  for (const Row &row : rows) {
    ut::Context context(std::string(row.name) + " " + row.link);
    Result link = runTool({"cat", in(row.name), row.link});
    Result carrier = runTool({"cat", in(row.name), row.carrier});
    CHECK_EQ(link.status, 0);
    CHECK_EQ(carrier.status, 0);
    CHECK(carrier.out.size() > 100);
    CHECK_EQ(link.out.size(), carrier.out.size());
    CHECK(link.out == carrier.out);
  }

  // Data that only starts like the placeholder is the link's own.
  Result near = runTool({"cat", in("x-cpio-odc-near-canary"), "b"});
  CHECK_EQ(near.status, 0);
  CHECK_EQ(near.out.size(), 500u);
  CHECK_EQ(near.out.substr(0, 10), std::string("NULLcanary"));
  CHECK_EQ(near.out.back(), 'x');

  Result none = runTool({"cat", in("x-aar-links-no-data"), "a"});
  CHECK_EQ(none.status, 1);
  CHECK(none.out.empty());
  CHECK_CONTAINS(none.err, "no entry of its cluster has data");
  Result several = runTool({"cat", in("x-aar-links-several"), "c"});
  CHECK_EQ(several.status, 1);
  CHECK(several.out.empty());
  CHECK_CONTAINS(several.err, "several entries");
}

TEST("cat without a path writes the decoded stream or the data fork") {
  const char *const raws[] = {"gzip-cpio", "aea", "aea-zlib",      "pbzx",
                              "gzip",      "macbinary", "xip",
                              "xip-one-chunk", "xz-cpio", "bzip2-cpio",
                              "xz-cpio-odc", "xz", "bzip2", "xz-multi",
                              "bzip2-multi", "pbzx-odc", "pbzx-raw",
                              "pbzx-one-chunk", "pbzx-links", "pbzx-text",
                              "pbzx-empty", "pbzx-split-odc-raw",
                              "pbzx-split-odc-xz", "pbzx-split-newc-xz",
                              "pbzz-split-odc", "pbzx-split-aar-raw",
                              "pbzz-split-aar"};

  for (const char *name : raws) {
    ut::Context context(name);
    Result result = runTool({"cat", in(name)});
    CHECK_EQ(result.status, 0);
    CHECK(result.out == harness::readData(std::string(name) + ".raw"));
  }
}

TEST("-j gives the same stream and listing with any number of threads") {
  const char *const names[] = {"aea", "pbzx", "xip", "pbzx-odc"};

  for (const char *name : names) {
    for (const char *jobs : {"1", "2", "7"}) {
      ut::Context context(std::string(name) + " -j" + jobs);
      Result result = runTool({"-j", jobs, "cat", in(name)});
      CHECK_EQ(result.status, 0);
      CHECK(result.out == harness::readData(std::string(name) + ".raw"));
    }
  }

  for (const char *name : {"aea", "pbzx-odc"}) {
    Result one = runTool({"ls", "-j1", in(name)});
    Result many = runTool({"ls", "--jobs", "5", in(name)});
    CHECK_EQ(one.status, 0);
    CHECK_EQ(one.out, many.out);
  }
}

TEST("cat without a path is an error where the format has no stream") {
  const char *const names[] = {"xar", "cpio-odc", "aar", "udif"};

  for (const char *name : names) {
    ut::Context context(name);
    Result result = runTool({"cat", in(name)});
    CHECK_EQ(result.status, 1);
    CHECK(result.out.empty());
    CHECK_CONTAINS(result.err, "path");
  }
}

TEST("cat of a compressed XAR member checks both checksums") {
  // Damaged stored bytes: nothing is written.
  Result bad = runTool({"cat", in("xar-bad-archived"), "d/a.txt"});
  CHECK_EQ(bad.status, 1);
  CHECK(bad.out.empty());
  CHECK_CONTAINS(bad.err, "does not match");
  // The checksum of the decoded content can only be checked at the end.
  Result late = runTool({"cat", in("xar-bad-extracted"), "d/a.txt"});
  CHECK_EQ(late.status, 1);
  CHECK(!late.out.empty());
  CHECK_CONTAINS(late.err, "decoded content");
  Result skipped =
      runTool({"cat", "--no-verify", in("xar-bad-extracted"), "d/a.txt"});
  CHECK_EQ(skipped.status, 0);
  CHECK_EQ(skipped.out.size(), 3000u);
  Result stored = runTool({"cat", in("xar-compressed"), "d/run"});
  CHECK_EQ(stored.status, 0);
  CHECK_EQ(stored.out, std::string("\xcf\xfa\xed\xfe"));
  Result verbose = runTool({"-v", "cat", in("xar-compressed"), "d/a.txt"});
  CHECK_CONTAINS(verbose.err, "checksum of the stored member (sha1)");
  CHECK_CONTAINS(verbose.err, "checksum of the decoded member (sha1");
}

TEST("cat of a XAR member whose size is wrong or whose encoding is not known") {
  Result size = runTool({"cat", in("xar-bad-size"), "d/a.txt"});
  CHECK_EQ(size.status, 1);
  CHECK_CONTAINS(size.err, "but its size is");
  Result unknown = runTool({"cat", in("xar-unknown-encoding"), "d/a.txt"});
  CHECK_EQ(unknown.status, 4);
  CHECK(unknown.out.empty());
  CHECK_CONTAINS(unknown.err, "application/x-unknown");
}

TEST("cat of a hard link of a XAR archive reads the original") {
  Result result = runTool({"cat", in("xar-hardlinks"), "two"});
  CHECK_EQ(result.status, 0);
  CHECK_EQ(result.out, "shared data");
}

TEST("commands that a format does not have exit with 4") {
  struct Row {
    const char *name;
    const char *command;
    const char *argument;
  };
  const Row rows[] = {{"pbzx-text", "ls", nullptr}, {"gzip", "ls", nullptr},
                      {"pbzx-text", "x", nullptr},
                      {"pbzx-empty", "ls", nullptr},
                      {"xar", "dump", "0"},        {"xar", "bench", "1"},
                      {"xar", "rsrc", "x"},        {"cpio-odc", "dump", "0"},
                      {"aea", "rsrc", "x"},        {"xz", "ls", nullptr},
                      {"xz", "x", nullptr},        {"bzip2", "ls", nullptr},
                      {"bzip2", "x", nullptr},     {"xz-cpio", "dump", "0"}};

  for (const Row &row : rows) {
    ut::Context context(std::string(row.name) + " " + row.command);
    std::vector<std::string> args;
    args.push_back(row.command);
    args.push_back(in(row.name));

    if (row.argument)
      args.push_back(row.argument);

    Result result = runTool(args);
    CHECK_EQ(result.status, 4);
    CHECK(result.out.empty());
    CHECK_CONTAINS(result.err, "not supported");
  }

  Result path = runTool({"cat", in("pbzx-text"), "x"});
  CHECK_EQ(path.status, 4);
  CHECK_CONTAINS(path.err, "neither a cpio archive");
  Result gz = runTool({"cat", in("gzip"), "x"});
  CHECK_EQ(gz.status, 4);
  Result xz = runTool({"cat", in("xz"), "x"});
  CHECK_EQ(xz.status, 4);
  Result bz = runTool({"cat", in("bzip2"), "x"});
  CHECK_EQ(bz.status, 4);
}

TEST("a raw disk, as a UDRW image is, is read without a container") {
  // The disk of the "udif" image: it has no koly trailer.
  Result disk = runTool({"ls", in("udif-disk")});
  Result image = runTool({"ls", in("udif")});
  CHECK_EQ(disk.status, 0);
  CHECK_EQ(disk.out, image.out);
  CHECK(disk.err.find("CRC-32") == std::string::npos);

  Result info = runTool({"info", in("udif-disk")});
  CHECK_EQ(info.status, 0);
  CHECK_CONTAINS(info.out, "format: raw disk image\n");
  CHECK_CONTAINS(info.out, "partition 2: ");

  Result dump = runTool({"dump", in("udif-disk"), "2"});
  CHECK(dump.out == harness::readData("udif.part2"));
  CHECK_EQ(runTool({"bench", in("udif-disk"), "2"}).status, 0);
}

TEST("a disk without a file system that can be read") {
  // An HFS+ header where one would be, and zeros: the format is "disk".
  std::string data(4096, '\0');
  data.replace(1024, 4, std::string("H+\0\4", 4));
  const std::string path = ut::tmpDir() + "/header.img";
  REQUIRE(ut::writeFile(path, data));
  Result result = runTool({"ls", path});
  CHECK_EQ(result.status, 4);
  CHECK_CONTAINS(result.err, "no HFS+ volume");

  data.replace(1024, 4, std::string(4, '\0'));
  REQUIRE(ut::writeFile(path, data));
  CHECK_EQ(runTool({"ls", path}).status, 3);
}

TEST("info names the APFS volumes of images and containers") {
  for (const char *name :
       {"apfs-raw", "udif-apfs", "apfs-sealed", "udif-apfs-two",
        "apfs-encrypted", "apfs-broken-seal"}) {
    ut::Context context(name);
    Result info = runTool({"info", in(name)});
    CHECK_EQ(info.status, 0);

    for (const std::string &line :
         harness::splitLines(harness::readData(std::string(name) + ".info")))
      CHECK_CONTAINS(info.out, line);
  }

  // Only a sealed volume has a root hash.
  CHECK(runTool({"info", in("apfs-raw")}).out.find("root hash") ==
        std::string::npos);
  CHECK_CONTAINS(runTool({"info", in("apfs-sealed")}).out,
                 "not checked: the signature of the root hash");
}

TEST("a container that cannot be read is refused") {
  Result fusion = runTool({"ls", in("apfs-fusion")});
  CHECK_EQ(fusion.status, 4);
  CHECK_CONTAINS(fusion.err, "Fusion drives are not supported");
  CHECK_EQ(runTool({"info", in("apfs-fusion")}).status, 4);

  // Only the magic number is there.
  for (const char *name : {"apfs-magic", "udif-apfs-magic"}) {
    ut::Context context(name);

    for (const char *command : {"info", "ls"}) {
      Result result = runTool({command, in(name)});
      CHECK_EQ(result.status, 1);
      CHECK_CONTAINS(result.err, "the container superblock in block 0 is "
                                 "damaged");
    }
  }

  for (const char *command : {"info", "ls"}) {
    Result large = runTool({command, in("udif-apfs-gpt-4096")});
    CHECK_EQ(large.status, 4);
    CHECK_CONTAINS(large.err, "4096 byte sectors is not supported");
  }

  Result forced = runTool({"--format", "apfs", "ls", in("cpio-odc")});
  CHECK_EQ(forced.status, 1);
  CHECK_CONTAINS(forced.err, "there is no APFS container");

  Result none = runTool({"ls", in("udif-no-volume")});
  CHECK_EQ(none.status, 4);
  CHECK_CONTAINS(none.err, "no HFS+ volume");
  Result info = runTool({"info", in("udif-no-volume")});
  CHECK(info.out.find("APFS") == std::string::npos);
}

TEST("a partition of the type Apple_APFS that cannot be read is reported") {
  const struct {
    const char *name;
    const char *reason;
  } cases[] = {{"udif-apfs-no-magic", "superblock in block 0 is damaged"},
               {"udif-apfs-bad-chunk", "unsupported zlib compression method"}};

  for (const auto &c : cases) {
    ut::Context context(c.name);

    for (const char *command : {"info", "ls"}) {
      Result result = runTool({command, in(c.name)});
      CHECK_EQ(result.status, 1);
      CHECK_CONTAINS(result.err, c.reason);
    }

    Result volume = runTool({"ls", "--volume", "0", in(c.name)});
    CHECK_EQ(volume.status, 1);
    CHECK_CONTAINS(volume.err, c.reason);
  }
}

TEST("an APFS container that is left out is named") {
  Result damaged = runTool({"ls", in("udif-apfs-one-damaged")});
  CHECK_EQ(damaged.status, 0);
  CHECK_CONTAINS(damaged.err, "volume 'Other'");
  CHECK_CONTAINS(damaged.err,
                 "warning: the APFS container in partition 0 cannot be read: "
                 "the container superblock in block 0 is damaged");
  CHECK_EQ(runTool({"info", in("udif-apfs-one-damaged")}).status, 1);

  // A partition table with one container many times would take hours.
  Result overlap = runTool({"ls", in("udif-apfs-overlap")});
  CHECK_EQ(overlap.status, 0);
  CHECK_CONTAINS(overlap.err, "volume 'Fixture'");
  CHECK_CONTAINS(overlap.err, "partition 1 cannot be read: the partition "
                              "overlaps another one");
}

TEST("ls -s does not read APFS files that are far larger than the image") {
  Result list = runTool({"ls", "-s", in("apfs-huge-hole")});
  CHECK_EQ(list.status, 2);
  CHECK_CONTAINS(list.out, "\t72057594037923840\t0\tplain\tERROR not read, "
                           "the files have far more data than the image\n");

  // The other files are read.
  for (const std::string &line :
       harness::splitLines(harness::readData("apfs-raw.lss"))) {
    if (line.compare(0, 8, "big.bin\t") != 0)
      CHECK_CONTAINS(list.out, line);
  }

  CHECK_EQ(runTool({"ls", in("apfs-huge-hole")}).status, 0);
}

TEST("--volume chooses one of the APFS volumes") {
  Result several = runTool({"ls", in("udif-apfs-two")});
  CHECK_EQ(several.status, 4);
  CHECK(several.out.empty());
  CHECK_CONTAINS(several.err, "several volumes; choose one with --volume: "
                              "0 'First', 1 'Second'");

  const Result first = runTool({"cat", "--volume", "First",
                                in("udif-apfs-two"), "d/a.txt"});
  const Result second = runTool({"cat", "--volume=1", in("udif-apfs-two"),
                                 "d/a.txt"});
  CHECK_EQ(first.status, 0);
  CHECK_EQ(second.status, 0);
  CHECK_EQ(first.out.size(), 3000u);
  // The files of the second volume end with its marker.
  CHECK_EQ(second.out, first.out + "2");

  Result missing = runTool({"ls", "--volume", "2", in("udif-apfs-two")});
  CHECK_EQ(missing.status, 1);
  CHECK_CONTAINS(missing.err, "no such volume '2'");

  Result twins = runTool({"ls", "--volume", "Twin", in("apfs-twins")});
  CHECK_EQ(twins.status, 4);
  CHECK_CONTAINS(twins.err, "several volumes have the name 'Twin'");
  CHECK_EQ(runTool({"ls", "--volume", "1", in("apfs-twins")}).status, 0);

  // The only volume that can be read is taken, the encrypted one is not.
  Result open = runTool({"ls", in("apfs-encrypted")});
  CHECK_EQ(open.status, 0);
  CHECK_CONTAINS(open.err, "volume 'Open'");
  Result locked = runTool({"ls", "--volume", "Locked", in("apfs-encrypted")});
  CHECK_EQ(locked.status, 4);
  CHECK_CONTAINS(locked.err, "volume 'Locked': the volume is encrypted");
  Result only = runTool({"ls", in("apfs-encrypted-only")});
  CHECK_EQ(only.status, 4);
  CHECK(only.out.empty());
  CHECK_CONTAINS(only.err, "the volume is encrypted");

  Result hfs = runTool({"ls", "--volume", "0", in("udif")});
  CHECK_EQ(hfs.status, 4);
  CHECK_CONTAINS(hfs.err, "the image has no APFS volume");
  Result other = runTool({"ls", "--volume", "0", in("cpio-odc")});
  CHECK_EQ(other.status, 4);
  CHECK_CONTAINS(other.err, "--volume is only for APFS volumes");
}

TEST("an image with HFS+ and APFS shows HFS+ unless --volume is given") {
  Result hfs = runTool({"ls", "-s", in("udif-mixed")});
  CHECK_EQ(hfs.status, 0);
  CHECK_CONTAINS(hfs.err, "this is the HFS+ volume");
  CHECK_EQ(hfs.out, harness::readData("udif-mixed.lss"));
  Result apfs = runTool({"ls", "-s", "--volume", "Fixture", in("udif-mixed")});
  CHECK_EQ(apfs.status, 0);
  CHECK_EQ(apfs.out, harness::readData("udif-mixed-apfs.lss"));
}

TEST("the data of a sealed APFS volume is checked unless --no-verify") {
  Result list = runTool({"ls", "-s", in("apfs-data-changed")});
  CHECK_EQ(list.status, 2);
  CHECK_CONTAINS(list.out, "does not match its hash");
  Result cat = runTool({"cat", in("apfs-data-changed"), "big.bin"});
  CHECK_EQ(cat.status, 1);
  CHECK_CONTAINS(cat.err, "does not match its hash");
  Result x = runTool({"x", in("apfs-data-changed"), "-C",
                      ut::tmpDir() + "/changed", "--", "big.bin"});
  CHECK_EQ(x.status, 1);
  CHECK(!ut::pathExists(ut::tmpDir() + "/changed/big.bin"));
  // Plain "ls" reads no file.
  CHECK_EQ(runTool({"ls", in("apfs-data-changed")}).status, 0);

  Result skipped = runTool({"cat", "--no-verify", "-v",
                            in("apfs-data-changed"), "big.bin"});
  CHECK_EQ(skipped.status, 0);
  CHECK_EQ(skipped.out.size(), 70000u);
  CHECK_CONTAINS(skipped.err, "the hashes of the file data (--no-verify)");
  CHECK_EQ(runTool({"ls", "-s", "--no-verify", in("apfs-data-changed")}).status,
           0);

  Result checked = runTool({"-v", "cat", in("apfs-sealed"), "d/a.txt"});
  CHECK_EQ(checked.status, 0);
  CHECK_CONTAINS(checked.err, "the hashes of the file data that was read");
  Result broken = runTool({"ls", in("apfs-broken-seal")});
  CHECK_EQ(broken.status, 0);
  CHECK_CONTAINS(broken.err, "the seal of volume 'Fixture' is broken");
}

TEST("rsrc writes the resource fork of an APFS file, or fails") {
  Result fork = runTool({"rsrc", in("apfs-raw"), "fork"});
  CHECK_EQ(fork.status, 0);
  CHECK_EQ(fork.out.size(), 9000u);

  for (const char *path : {"two", "d"}) {
    ut::Context context(path);
    Result none = runTool({"rsrc", in("apfs-raw"), path});
    CHECK_EQ(none.status, 1);
    CHECK(none.out.empty());
    CHECK_CONTAINS(none.err, "has no resource fork");
  }

  // The hashes of a sealed volume cover this fork, but not the stored fork of
  // a compressed file.
  Result checked = runTool({"-v", "rsrc", in("apfs-sealed"), "fork"});
  CHECK_EQ(checked.status, 0);
  CHECK_CONTAINS(checked.err, "checked: the hashes of the resource fork");
  Result packed = runTool({"-v", "rsrc", in("apfs-sealed"), "packed"});
  CHECK_EQ(packed.status, 0);
  CHECK_CONTAINS(packed.err, "not checked: the resource fork, which has "
                             "compressed data");

  Result missing = runTool({"rsrc", in("apfs-raw"), "nothing"});
  CHECK_EQ(missing.status, 1);
  CHECK_CONTAINS(missing.err, "no such file");
}

TEST("APFS files with LZFSE need a build with LZFSE") {
  Result list = runTool({"ls", "-s", in("apfs-lzfse")});
  Result cat = runTool({"cat", in("apfs-lzfse"), "packed"});

  if (compress::lzfseAvailable()) {
    CHECK_EQ(list.status, 0);
    CHECK_EQ(cat.status, 0);
    CHECK_EQ(cat.out.size(), 3000u);
  } else {
    CHECK_EQ(list.status, 2);
    CHECK_CONTAINS(list.out, "LZFSE=1");
    CHECK_EQ(cat.status, 4);
    CHECK_CONTAINS(cat.err, "LZFSE=1");
  }
}

TEST("an APFS container has no partitions or decoded stream") {
  CHECK_EQ(runTool({"dump", in("apfs-raw"), "0"}).status, 4);
  CHECK_EQ(runTool({"bench", in("apfs-raw"), "1"}).status, 4);
  Result cat = runTool({"cat", in("apfs-raw")});
  CHECK_EQ(cat.status, 1);
  CHECK_CONTAINS(cat.err, "need a path");
}

TEST("dump writes a partition and the bytes are the volume") {
  const std::string volume = harness::readData("udif.part2");
  Result result = runTool({"dump", in("udif"), "2"});
  CHECK_EQ(result.status, 0);
  CHECK(result.out == volume);
  Result none = runTool({"dump", in("udif"), "9"});
  CHECK_EQ(none.status, 1);
  CHECK_CONTAINS(none.err, "no such partition");
  // The same through the MacBinary wrapper.
  Result wrapped = runTool({"dump", in("macbinary"), "2"});
  CHECK(wrapped.out == volume);
}

TEST("bench reads the disk with several threads") {
  Result result = runTool({"bench", in("udif"), "3"});
  CHECK_EQ(result.status, 0);
  CHECK_CONTAINS(result.out, "3 threads:");
  CHECK_CONTAINS(result.out, "MB/s of disk");
}

TEST("bench decodes an .xip and an AEA file with several threads") {
  const char *const names[] = {"xip", "xip-one-chunk", "aea", "aea-zlib"};

  for (const char *name : names) {
    ut::Context context(name);
    Result result = runTool({"bench", in(name), "3"});
    CHECK_EQ(result.status, 0);
    CHECK_CONTAINS(result.out, "3 threads:");
    CHECK_CONTAINS(result.out, "MB/s of decoded data");
  }

  // The SHA-256 of each segment is checked as in cat.
  Result bad = runTool({"bench", in("aea-bad-segment"), "2"});
  CHECK_EQ(bad.status, 1);
  Result skipped =
      runTool({"bench", "--no-verify", in("aea-bad-segment"), "2"});
  CHECK_EQ(skipped.status, 0);

  // Other formats with chunks do not have it.
  Result pbzx = runTool({"bench", in("pbzx"), "2"});
  CHECK_EQ(pbzx.status, 4);
}

TEST("rsrc writes the resource fork of a compressed file") {
  const std::vector<std::string> lines =
      harness::splitLines(harness::readData("udif-full.lss"));
  size_t checked = 0;

  for (const std::string &line : lines) {
    const std::vector<std::string> f = harness::splitTabs(line);

    if (f.size() < 10 || f[8] != "decmpfs-rsrc")
      continue;

    Result result = runTool({"rsrc", in("udif-full"), f[0]});
    CHECK_EQ(result.status, 0);
    CHECK(!result.out.empty());
    // The forks of a volume behind an HFS wrapper are at another place.
    Result wrapped = runTool({"rsrc", in("udif-wrapper"), f[0]});
    CHECK_EQ(wrapped.status, 0);
    CHECK_EQ(wrapped.out, result.out);
    checked++;
  }

  CHECK(checked > 0);
  Result missing = runTool({"rsrc", in("udif-full"), "none"});
  CHECK_EQ(missing.status, 1);
  CHECK_CONTAINS(missing.err, "no such file");
}

TEST("info shows the structure of every format") {
  const char *const names[] = {"cpio-odc", "cpio-newc", "cpio-crc", "gzip-cpio",
                               "aar",
                               "aea", "aea-zlib", "xar",       "xar-compressed",
                               "xar-encodings",
                               "xar-signed", "pbzx",    "gzip", "udif",
                               "macbinary", "xip",
                               "xz", "bzip2", "xz-multi", "bzip2-multi",
                               "xz-cpio", "bzip2-cpio", "xz-cpio-odc",
                               "pbzx-text", "pkg-flat", "pkg-flat-xz-plain",
                               "pkg-product"};

  for (const char *name : names) {
    ut::Context context(name);
    Result result = runTool({"info", in(name)});
    CHECK_EQ(result.status, 0);

    for (const std::string &want :
         harness::splitLines(harness::readData(std::string(name) + ".info")))
      CHECK_CONTAINS(result.out, want);

    // Every info says what it checked and what it did not.
    CHECK_CONTAINS(result.out, "checked: ");
    CHECK_CONTAINS(result.out, "not checked: ");
  }
}

TEST("-v tells what ls and cat checked") {
  Result result = runTool({"-v", "cat", in("xar"), "d/a.txt"});
  CHECK_EQ(result.status, 0);
  CHECK_CONTAINS(result.err, "checked: checksum of the member (sha1)");
  Result skipped = runTool({"-v", "--no-verify", "cat", in("xar"), "d/a.txt"});
  CHECK_CONTAINS(skipped.err, "not checked: checksum of the member");
}

TEST("AEA segments are checked unless --no-verify is given") {
  Result bad = runTool({"ls", in("aea-bad-segment")});
  CHECK_EQ(bad.status, 1);
  CHECK_CONTAINS(bad.err, "recognized as Apple Encrypted Archive");
  Result skipped = runTool({"ls", "--no-verify", in("aea-bad-segment")});
  CHECK_EQ(skipped.status, 0);
  CHECK(skipped.out == harness::readData("aea-bad-segment.ls"));
  Result good = runTool({"-v", "ls", in("aea")});
  CHECK_CONTAINS(good.err, "checked: SHA-256 of each segment");
}

TEST("a damaged file is reported as recognized but damaged") {
  struct Row {
    const char *name;
    const char *command;
  };
  const Row rows[] = {{"xar-cut", "ls"},       {"cpio-newc-cut", "ls"},
                      {"pbzx-cut", "cat"},      {"gzip-bad-crc", "cat"},
                      {"xz-bad-data", "cat"},   {"bzip2-bad-data", "cat"},
                      {"xz-cut", "cat"},        {"bzip2-cut", "cat"},
                      {"xz-bad-data", "info"},  {"bzip2-cut", "info"},
                      {"pkg-cut-payload", "ls"}, {"pkg-cut-payload", "info"},
                      {"pkg-bad-payload", "cat"},
                      {"udif-bad", "info"}};

  for (const Row &row : rows) {
    ut::Context context(row.name);
    Result result = runTool({row.command, in(row.name)});
    CHECK_EQ(result.status, 1);
    CHECK_CONTAINS(result.err, "recognized as");
    CHECK_CONTAINS(result.err, "cannot be read");
  }
}

TEST("a late checksum error leaves the data that was written before it") {
  Result result = runTool({"cat", in("gzip-bad-crc")});
  CHECK_EQ(result.status, 1);
  CHECK(!result.out.empty());
}

TEST("a file of no known format exits with 3") {
  const char *const names[] = {"unknown", "empty", "short"};

  for (const char *name : names) {
    ut::Context context(name);
    Result result = runTool({"ls", in(name)});
    CHECK_EQ(result.status, 3);
    CHECK(result.out.empty());
    CHECK_CONTAINS(result.err, "unknown format");
    CHECK_NOT_CONTAINS(result.err, "recognized as");
  }

  Result forced = runTool({"--format", "xar", "ls", in("unknown")});
  CHECK_EQ(forced.status, 1);
  CHECK_CONTAINS(forced.err, "recognized as XAR archive but cannot be read");
}

TEST("--format overrides the detection") {
  // The gzip stream holds no cpio archive, but is read as a gzip stream.
  Result result = runTool({"--format", "gzip", "cat", in("gzip-cpio")});
  CHECK_EQ(result.status, 0);
  CHECK(result.out == harness::readData("gzip-cpio.raw"));
  // A cpio archive is not a gzip stream.
  Result wrong = runTool({"--format=gzip", "cat", in("cpio-newc")});
  CHECK_EQ(wrong.status, 1);
}

TEST("a missing file is an error") {
  Result result = runTool({"info", harness::dataFile("none.in")});
  CHECK_EQ(result.status, 1);
  CHECK(result.out.empty());
}

TEST("an installer package lists Payload and Scripts as directories") {
  Result result = runTool({"ls", in("pkg-flat")});
  CHECK_EQ(result.status, 0);
  CHECK_CONTAINS(result.out, "Payload\tdir\t755\t501\t20\t1700000300\t-\t-\n");
  CHECK_CONTAINS(result.out, "Payload/d/a.txt\tfile\t644\t501\t20\t");
  // The archive of Scripts has no entry ".", so the directory is made up.
  CHECK_CONTAINS(result.out, "Scripts\tdir\t755\t0\t0\t1700000000\t-\t-\n");
  CHECK_NOT_CONTAINS(result.out, "\n./");
  // --format xar shows the members as files; --format pkg forces the view.
  Result plain = runTool({"--format", "xar", "ls", in("pkg-flat")});
  CHECK_EQ(plain.status, 0);
  CHECK_CONTAINS(plain.out, "Payload\tfile\t");
  CHECK_NOT_CONTAINS(plain.out, "Payload/");
  Result forced = runTool({"--format", "pkg", "ls", in("pkg-flat")});
  CHECK_EQ(forced.out, result.out);
  Result detected = runTool({"info", in("pkg-flat")});
  CHECK_CONTAINS(detected.out, "parts that are cpio archives: Payload (gzip");
}

TEST("cat reads a member of a package, a file of its tree and a path that is a "
     "directory") {
  Result member = runTool({"cat", in("pkg-flat"), "PackageInfo"});
  CHECK_EQ(member.status, 0);
  CHECK_EQ(member.out, "<pkg-info format-version=\"2\"/>");
  Result deep = runTool({"cat", in("pkg-flat"), "./Payload/d/a.txt"});
  CHECK_EQ(deep.status, 0);
  CHECK_EQ(deep.out.size(), 3000u);
  Result link = runTool({"cat", in("pkg-flat"), "Payload/d/lnk"});
  CHECK_EQ(link.out, "a.txt\n");
  Result script =
      runTool({"cat", in("pkg-product"), "Foo.pkg/Scripts/postinstall"});
  CHECK_EQ(script.status, 0);
  CHECK_EQ(script.out, "#!/bin/sh\necho done\n");
  for (const char *path : {"Payload", "Scripts", "Foo.pkg/Payload/d"}) {
    ut::Context context(path);
    const char *archive = path[0] == 'F' ? "pkg-product" : "pkg-flat";
    Result dir = runTool({"cat", in(archive), path});
    CHECK_EQ(dir.status, 1);
    CHECK_CONTAINS(dir.err, "is a directory");
  }

  Result missing = runTool({"cat", in("pkg-flat"), "Payload/none"});
  CHECK_EQ(missing.status, 1);
  CHECK_CONTAINS(missing.err, "no such entry");
}

TEST("a Payload that is not a cpio archive, or that the XAR archive "
     "compresses, stays a file") {
  Result result = runTool({"ls", in("pkg-opaque")});
  CHECK_EQ(result.status, 0);
  CHECK_CONTAINS(result.out, "Payload\tfile\t");
  CHECK_CONTAINS(result.out, "Scripts\tfile\t");
  CHECK_NOT_CONTAINS(result.out, "Payload/");
  // A gzip stream that cannot be decoded is an error, not a file.
  Result bad = runTool({"ls", in("pkg-bad-payload")});
  CHECK_EQ(bad.status, 1);
  CHECK_CONTAINS(bad.err, "'Payload': the gzip stream cannot be decoded: ");
  Result cut = runTool({"ls", in("pkg-cut-payload")});
  CHECK_EQ(cut.status, 1);
  CHECK_CONTAINS(cut.err, "installer package");
}

TEST("compression status is independent of path names") {
  for (const char *name : {"aea-4", "aea-b"}) {
    Result result = runTool({"info", in(name)});
    CHECK_EQ(result.status, 4);
    CHECK_CONTAINS(result.err, "unsupported compression");
  }

  Result missing = runTool({"cat", in("aea"), "LZFSE=1"});
  CHECK_EQ(missing.status, 1);
  CHECK_CONTAINS(missing.err, "LZFSE=1");

  if (compress::lzfseAvailable()) {
    Result info = runTool({"info", in("aea-lzfse")});
    CHECK_EQ(info.status, 0);
    CHECK_CONTAINS(info.out, "LZFSE, SHA-256");
  }
}

TEST("LZFSE data is read with the library and not supported without it") {
  const char *const names[] = {"udif-lzfse", "aea-lzfse", "pbze-aar"};

  for (const char *name : names) {
    ut::Context context(name);

    if (compress::lzfseAvailable()) {
      checkListing(name, {"ls", in(name)}, "ls", 0);
      checkListing(name, {"ls", in(name), "-s"}, "lss", 0);
    } else {
      for (const char *command : {"ls", "info"}) {
        if (std::string(name) == "pbze-aar" && std::string(command) == "info")
          continue;

        Result result = runTool({command, in(name)});
        CHECK_EQ(result.status, 4);
        CHECK(result.out.empty());
        CHECK_CONTAINS(result.err, "LZFSE=1");
      }
    }
  }

  // The payload of the AEA file, and the stream of the pbze file, and cat of
  // an entry of each.
  for (const char *name : {"aea-lzfse", "pbze-aar"}) {
    ut::Context context(name);
    Result result = runTool({"cat", in(name), "d/a.txt"});

    if (compress::lzfseAvailable()) {
      CHECK_EQ(result.status, 0);
      CHECK_EQ(result.out.size(), 3000u);
      Result stream = runTool({"cat", in(name)});
      CHECK_EQ(stream.status, 0);
      CHECK(stream.out == harness::readData(std::string(name) + ".raw"));
    } else {
      CHECK_EQ(result.status, 4);
      CHECK_CONTAINS(result.err, "LZFSE=1");
    }
  }
}

TEST("info takes the compression of an empty stream from its magic") {
  for (const char *name : {"pbze", "pbzz"}) {
    Result result = runTool({"info", in(std::string(name) + "-empty")});
    CHECK_EQ(result.status, 0);
    CHECK_CONTAINS(result.out, std::string("format: ") + name);
  }
}

TEST("the content probe limits the stored size before decoding") {
  Result result = runTool({"info", in("pbzz-large")});
  CHECK_EQ(result.status, 0);
  CHECK_CONTAINS(result.out, "too large");
}

TEST("pbz streams can mix compressed and raw chunks of different sizes") {
  for (const char *name : {"pbzx-mixed", "pbzz-mixed", "pbze-mixed"}) {
    Result info = runTool({"info", in(name)});
    CHECK_EQ(info.status, 0);
    CHECK_CONTAINS(info.out, "chunks: 2 (1 stored raw)");
    Result stream = runTool({"cat", in(name)});

    if (std::string(name) == "pbze-mixed" && !compress::lzfseAvailable()) {
      CHECK_EQ(stream.status, 4);
    } else {
      CHECK_EQ(stream.status, 0);
      CHECK(stream.out == harness::readData(std::string(name) + ".raw"));
    }
  }
}

TEST("streams of other compressions: zlib is read, LZ4 is not supported") {
  for (const char *name : {"pbzz-aar", "pbzz-cpio"}) {
    ut::Context context(name);
    checkListing(name, {"ls", in(name)}, "ls", 0);
    checkListing(name, {"ls", in(name), "-s"}, "lss", 0);
    Result stream = runTool({"cat", in(name)});
    CHECK_EQ(stream.status, 0);
    CHECK(stream.out == harness::readData(std::string(name) + ".raw"));
    Result entry = runTool({"cat", in(name), "d/a.txt"});
    CHECK_EQ(entry.status, 0);
    CHECK_EQ(entry.out.size(), 3000u);
  }

  Result info = runTool({"info", in("pbzz-aar")});
  CHECK_CONTAINS(info.out, "format: pbzz stream (zlib chunks)");
  CHECK_CONTAINS(info.out, "content: an Apple Archive stream");

  for (const std::vector<std::string> &args :
       {std::vector<std::string>{"ls", in("pbz4-mixed")},
        std::vector<std::string>{"cat", in("pbz4-mixed")},
        std::vector<std::string>{"ls", in("pbz4-aar")},
        std::vector<std::string>{"cat", in("pbz4-aar"), "d/a.txt"},
        std::vector<std::string>{"cat", in("pbz4-aar")}}) {
    Result result = runTool(args);
    CHECK_EQ(result.status, 4);
    CHECK_CONTAINS(result.err, "LZ4");
  }

  Result infoLz4 = runTool({"info", in("pbz4-aar")});
  CHECK_CONTAINS(infoLz4.out, "format: pbz4 stream (LZ4 chunks)");
}

// A signature that the built-in Apple root accepts cannot be made here;
// common/tests/formats/archive/xar-signature.cpp checks signed archives
// with a test root.
TEST("--verify-signature refuses unsigned archives and other formats") {
  const char *const commands[] = {"info", "ls", "cat"};

  for (const char *command : commands) {
    ut::Context context(command);
    Result aea = runTool({"--verify-signature", command, in("aea")});
    CHECK_EQ(aea.status, 1);
    CHECK(aea.out.empty());
    CHECK(!aea.err.empty());

    Result notSigned = runTool({"--verify-signature", command, in("xar")});
    CHECK_EQ(notSigned.status, 1);
    CHECK(notSigned.out.empty());
    CHECK_CONTAINS(notSigned.err, "not signed: the archive has no RSA or "
                                  "CMS signature");
  }

  Result xip = runTool({"--verify-signature", "ls", in("xip")});
  CHECK_EQ(xip.status, 1);
  CHECK(xip.out.empty());
  CHECK_CONTAINS(xip.err, "not signed");

  Result cpio = runTool({"--verify-signature", "ls", in("cpio-odc")});
  CHECK_EQ(cpio.status, 4);
  CHECK(cpio.out.empty());
  CHECK_CONTAINS(cpio.err, "--verify-signature supports .aea, .xip and "
                           ".pkg files and known Xcode disk images");

  // x fails before it creates the target.
  const std::string target = ut::tmpDir() + "/verify-target";
  Result aea = runTool({"--verify-signature", "x", in("aea"), "-C", target});
  CHECK_EQ(aea.status, 1);
  CHECK(!ut::pathExists(target));

  Result x = runTool({"--verify-signature", "x", in("xar"), "-C", target});
  CHECK_EQ(x.status, 1);
  CHECK(!ut::pathExists(target));

  // Without the option, the same archive is read as before.
  Result plain = runTool({"ls", in("xar")});
  CHECK_EQ(plain.status, 0);
}

// The Apple-signed formats never go through the table of known archives, and
// a disk image goes through it before anything is read or written.
TEST("--verify-signature accepts a disk image that is a known archive") {
  const std::string line =
      "Known archive (Xcode 3.1, 9M2199; SHA-256 matches, confirmed by "
      "xcodereleases)";

  for (const char *name : {"udif", "macbinary"}) {
    ut::Context context(name);
    // Of a MacBinary file the data fork is looked up, not the file.
    const bool fork = std::string(name) == "macbinary";
    const Result plain = runTool({"ls", in(name)});
    REQUIRE(plain.status == 0);

    {
      harness::KnownArchiveFixture known(in(name), /*right=*/true, fork);
      Result info = runTool({"--verify-signature", "info", in(name)});
      CHECK_EQ(info.status, 0);
      CHECK_CONTAINS(info.out,
                     "checked: " + (fork ? line.substr(0, line.size() - 1) +
                                               "; data fork of a MacBinary "
                                               "file)"
                                         : line));
      if (fork)
        CHECK_CONTAINS(info.out, "the MacBinary header and the resource "
                                 "fork");
      CHECK_CONTAINS(info.out, "not checked: a signature of the archive "
                               "(Apple did not sign it)");
      // Not listed a second time by the description of the image.
      CHECK_NOT_CONTAINS(info.out, "; the signature");

      Result listing = runTool({"--verify-signature", "ls", in(name)});
      CHECK_EQ(listing.status, 0);
      CHECK_EQ(listing.out, plain.out);

      const std::string target = ut::tmpDir() + "/known-" + name;
      Result x = runTool({"--verify-signature", "x", in(name), "-C", target});

      // The image has names that differ only in case, which a file system
      // without case sensitivity (the default of macOS) cannot hold.
      if (ignoresCase()) {
        CHECK_EQ(x.status, 1);
        CHECK_CONTAINS(x.err, "collides with another entry");
      } else {
        CHECK_EQ(x.status, 0);
        CHECK(ut::pathExists(target));
      }
    }

    // The same size with another hash, and no entry of that size, keep the
    // refusal; with the option off the entry is not looked at.
    {
      harness::KnownArchiveFixture other(in(name), /*right=*/false, fork);
      Result refused = runTool({"--verify-signature", "ls", in(name)});
      CHECK_EQ(refused.status, 4);
      CHECK(refused.out.empty());
      CHECK_CONTAINS(refused.err, "--verify-signature supports .aea, .xip "
                                  "and .pkg files and known Xcode disk "
                                  "images");
    }

    Result none = runTool({"--verify-signature", "ls", in(name)});
    CHECK_EQ(none.status, 4);
    CHECK(none.out.empty());

    const std::string target = ut::tmpDir() + "/known-refused-" + name;
    harness::KnownArchiveFixture other(in(name), /*right=*/false, fork);
    Result x = runTool({"--verify-signature", "x", in(name), "-C", target});
    CHECK_EQ(x.status, 4);
    CHECK(!ut::pathExists(target));
  }

  // The whole MacBinary file in the table is not its data fork.
  {
    harness::KnownArchiveFixture whole(in("macbinary"));
    Result result = runTool({"--verify-signature", "ls", in("macbinary")});
    CHECK_EQ(result.status, 4);
  }

  // A XAR archive and an AEA file that are in the table are still checked for
  // their signature.
  for (const char *name : {"xar", "aea", "xip"}) {
    ut::Context context(name);
    harness::KnownArchiveFixture known(in(name));
    Result result = runTool({"--verify-signature", "ls", in(name)});
    CHECK_EQ(result.status, 1);
    CHECK(result.out.empty());
    CHECK_NOT_CONTAINS(result.err, "Known archive");
  }
}
