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
 *  exception for OpenSSL; see ditto/COPYING.                         *
 ***********************************************************************/

#include <sys/stat.h>
#include <unistd.h>

#include "common/formats/archive/apple-double.h"
#include "common/formats/archive/cpio-writer.h"
#include "common/formats/archive/zip-writer.h"
#include "harness/run.h"
#include "test-framework/test.h"

using harness::Sandbox;

namespace {

// An entry of a hostile or unusual archive. A name ending in '/' is a
// directory; 'mode' with the file type makes a link or another kind.
struct Entry {
  std::string name;
  std::string data;
  uint32_t mode;
};

const uint32_t File = 0100644, Link = 0120755, Dir = 040755;

// A ZIP archive with these names, written byte by byte so that any name and
// type can be in it: stored entries without extra fields.
std::string makeZip(const std::vector<Entry> &entries);

std::string makeCpio(const std::vector<Entry> &entries) {
  compress::MemorySink sink;
  archive::CpioWriter writer(sink);
  std::string error;
  uint64_t inode = 0;

  for (const Entry &item : entries) {
    archive::CpioEntry entry;
    entry.name = item.name;
    entry.mode = item.mode;
    entry.ino = inode++;
    entry.nlink = 1;
    entry.mtime = 1000000000;
    entry.size = item.data.size();
    REQUIRE(writer.addEntry(entry, error));
    REQUIRE(writer.writeData(
        reinterpret_cast<const uint8_t *>(item.data.data()), item.data.size(),
        error));
  }

  REQUIRE(writer.finish(error));
  return std::string(sink.bytes.begin(), sink.bytes.end());
}

void put16(std::string &out, uint32_t value) {
  out += static_cast<char>(value & 0xff);
  out += static_cast<char>((value >> 8) & 0xff);
}

void put32(std::string &out, uint32_t value) {
  put16(out, value);
  put16(out, value >> 16);
}

uint32_t crc(const std::string &data) {
  uint32_t value = 0xffffffff;

  for (const char c : data) {
    value ^= static_cast<uint8_t>(c);

    for (int i = 0; i < 8; i++)
      value = (value >> 1) ^ (0xedb88320 & (0 - (value & 1)));
  }

  return ~value;
}

std::string makeZip(const std::vector<Entry> &entries) {
  std::string out, central;

  for (const Entry &entry : entries) {
    const uint32_t at = static_cast<uint32_t>(out.size());
    std::string common;
    put16(common, 20);
    put16(common, 0); // flags
    put16(common, 0); // stored
    put32(common, 0x52210000); // 2021-01-01
    put32(common, crc(entry.data));
    put32(common, static_cast<uint32_t>(entry.data.size()));
    put32(common, static_cast<uint32_t>(entry.data.size()));
    put16(common, static_cast<uint32_t>(entry.name.size()));
    put16(common, 0); // extra
    put32(out, 0x04034b50);
    out += common + entry.name + entry.data;
    put32(central, 0x02014b50);
    put16(central, 3 << 8 | 20);
    central += common;
    put16(central, 0); // comment
    put16(central, 0); // disk
    put16(central, 0); // internal attributes
    put32(central, entry.mode << 16);
    put32(central, at);
    central += entry.name;
  }

  const uint32_t start = static_cast<uint32_t>(out.size());
  out += central;
  put32(out, 0x06054b50);
  put32(out, 0);
  put16(out, static_cast<uint32_t>(entries.size()));
  put16(out, static_cast<uint32_t>(entries.size()));
  put32(out, static_cast<uint32_t>(central.size()));
  put32(out, start);
  put16(out, 0);
  return out;
}

std::vector<std::string> extractArgs(bool zip, const std::string &from,
                                     const std::string &to) {
  std::vector<std::string> args = {"-x", from, to};

  if (zip)
    args.insert(args.begin() + 1, "-k");

  return args;
}

// Extracts an archive of these entries into "out/target" and tells whether
// it succeeded; the sentinels beside and above the target must stay.
bool extract(bool zip, const std::vector<Entry> &entries,
             std::string *message = nullptr) {
  harness::write("a", zip ? makeZip(entries) : makeCpio(entries));
  const harness::Result result =
      harness::run(extractArgs(zip, "a", "out/target"));
  CHECK_EQ(harness::read("out/sentinel"), "safe");
  CHECK_EQ(harness::read("out/outside/sentinel"), "safe");
  CHECK_EQ(harness::tree("out/outside"), "sentinel");

  if (message)
    *message = result.err;
  else if (result.status != 0)
    CHECK_EQ(result.err, "");

  return result.status == 0;
}

void makeSentinels() {
  harness::write("out/sentinel", "safe");
  harness::write("out/outside/sentinel", "safe");
}

} // namespace

TEST("archives that ditto wrote are extracted again") {
  Sandbox sandbox;
  harness::write("src/a", "a", 0600);
  harness::write("src/sub/b", "b", 0751);
  harness::makeHardLink("src/a", "src/sub/hard");
  harness::makeLink("../a", "src/sub/l");
  harness::setTime("src/a", 1000000000, 0);
  harness::setTime("src/sub", 1000000002, 0);
  const bool attributes = harness::setAttribute("src/a", "user.a", "1") &&
                          harness::setAttribute("src/sub", "user.d", "2");

  for (const auto &options : std::vector<std::vector<std::string> >{
           {"-c"}, {"-c", "-z"}, {"-c", "-j"}, {"-ck"},
           {"-ck", "--sequesterRsrc"}}) {
    const bool zip = options[0] == "-ck";
    const std::string name = "out" + std::to_string(harness::tree(".").size());
    ut::Context context(options.back());
    std::vector<std::string> args = options;
    args.push_back("src");
    args.push_back(name + ".archive");
    harness::succeed(args);
    harness::succeed(extractArgs(zip, name + ".archive", name));
    CHECK_EQ(harness::tree(name), "a sub/ sub/b sub/hard sub/l@");
    CHECK_EQ(harness::read(name + "/a"), "a");
    CHECK_EQ(harness::modeOf(name + "/a"), 0600u);
    CHECK_EQ(harness::modeOf(name + "/sub/b"), 0751u);
    CHECK_EQ(harness::timeOf(name + "/a"), "1000000000.0");
    CHECK_EQ(harness::timeOf(name + "/sub"), "1000000002.0");
    CHECK_EQ(harness::linkTarget(name + "/sub/l"), "../a");
    // CPIO keeps hard links, ZIP splits them.
    CHECK_EQ(harness::sameFile(name + "/a", name + "/sub/hard"), !zip);

    if (attributes) {
      CHECK_EQ(harness::attributes(name + "/a"), "user.a=1");
      CHECK_EQ(harness::attributes(name + "/sub"), "user.d=2");
    }

    // Again over the result.
    harness::succeed(extractArgs(zip, name + ".archive", name));
    CHECK_EQ(harness::tree(name), "a sub/ sub/b sub/hard sub/l@");
  }
}

TEST("names that lead out of the destination are refused") {
  for (bool zip : {false, true}) {
    ut::Context context(zip ? "zip" : "cpio");
    Sandbox sandbox;
    makeSentinels();

    for (const char *name : {"../outside/x", "d/../../outside/x", "/tmp/x",
                             "d/../x", "../sentinel"}) {
      std::string message;
      CHECK(!extract(zip, {{"first", "1", File}, {name, "bad", File}},
                     &message));
      CHECK(!harness::exists("out/target"));
    }
  }
}

TEST("links of the archive cannot be written through") {
  for (bool zip : {false, true}) {
    ut::Context context(zip ? "zip" : "cpio");
    Sandbox sandbox;
    makeSentinels();
    std::string message;
    CHECK(!extract(zip, {{"l", "../outside", Link}, {"l/x", "bad", File}},
                   &message));
    CHECK(!extract(zip, {{"l/x", "bad", File}, {"l", "../outside", Link}},
                   &message));
    CHECK(!extract(zip,
                   {{"l", "../sentinel", Link}, {"l", "bad", File}},
                   &message));
    CHECK(!harness::exists("out/target"));
    // A link that points out is created, and not followed by a second run.
    CHECK(extract(zip, {{"l", "../outside", Link}}));
    CHECK_EQ(harness::linkTarget("out/target/l"), "../outside");
    CHECK(!extract(zip, {{"l/x", "bad", File}}, &message));
  }
}

TEST("links that exist in the destination are not followed") {
  for (bool zip : {false, true}) {
    ut::Context context(zip ? "zip" : "cpio");
    Sandbox sandbox;
    makeSentinels();
    harness::makeLink("../outside", "out/target/d");
    harness::makeLink("../sentinel", "out/target/f");
    std::string message;
    CHECK(!extract(zip, {{"first", "1", File}, {"d/x", "bad", File}},
                   &message));
    CHECK(!harness::exists("out/target/first"));
    CHECK(!extract(zip, {{"d/", "", Dir}}, &message));
    // The link itself is replaced, its target stays.
    CHECK(extract(zip, {{"f", "new", File}}));
    CHECK_EQ(harness::read("out/target/f"), "new");
    CHECK_EQ(harness::linkTarget("out/target/f"), "");
  }
}

TEST("conflicts inside of an archive are found before writing") {
  for (bool zip : {false, true}) {
    ut::Context context(zip ? "zip" : "cpio");
    Sandbox sandbox;
    makeSentinels();
    std::string message;
    CHECK(!extract(zip, {{"first", "1", File},
                         {"n", "file", File},
                         {"n/child", "x", File}},
                   &message));
    CHECK(!extract(zip, {{"first", "1", File},
                         {"n/", "", Dir},
                         {"n", "file", File}},
                   &message));
    CHECK(!harness::exists("out/target"));
    CHECK(!extract(zip, {{"first", "1", File}, {"dev", "", 020644}},
                   &message));
    CHECK(!harness::exists("out/target"));
  }
}

TEST("of two ZIP entries of one name the last one wins") {
  Sandbox sandbox;
  makeSentinels();
  CHECK(extract(true, {{"f", "one", File}, {"./f", "two", File}}));
  CHECK_EQ(harness::read("out/target/f"), "two");
}

TEST("modes: the special bits are dropped, mode 0 is the default") {
  Sandbox sandbox;
  makeSentinels();
  CHECK(extract(true, {{"d/", "", 040500},
                       {"d/f", "x", 0104755},
                       {"zero", "x", 0},
                       {"all", "x", 0100666}}));
  CHECK_EQ(harness::modeOf("out/target/d"), 0500u);
  CHECK_EQ(harness::modeOf("out/target/d/f"), 0755u);
  CHECK_EQ(harness::modeOf("out/target/zero"), 0644u);
  CHECK_EQ(harness::modeOf("out/target/all"), 0666u);
  REQUIRE(chmod("out/target/d", 0700) == 0);
}

TEST("modes without a file type and of directories without an entry") {
  Sandbox sandbox;
  makeSentinels();
  const mode_t old = umask(022);
  CHECK(extract(true, {{"a/b/f", "x", 0600}}));
  umask(old);
  CHECK_EQ(harness::modeOf("out/target/a"), 0755u);
  CHECK_EQ(harness::modeOf("out/target/a/b"), 0755u);
  CHECK_EQ(harness::modeOf("out/target/a/b/f"), 0644u);
}

TEST("damaged ZIP archives extract nothing") {
  Sandbox sandbox;
  const std::string good =
      makeZip({{"a", "first", File}, {"b", "second", File}});
  std::string badCrc = good;
  badCrc[badCrc.find("second")] = 'S';
  std::string front = "x" + good;

  const std::string cases[] = {
      badCrc,
      front,
      good.substr(0, good.size() - 1),
      good.substr(0, good.size() - 22),
      good.substr(0, good.size() / 2),
      std::string(),
      makeZip({}),
      "junk",
  };
  int i = 0;

  for (const std::string &bytes : cases) {
    ut::Context context(std::to_string(i++));
    harness::write("a.zip", bytes);
    const harness::Result result =
        harness::run({"-x", "-k", "a.zip", "out"});
    CHECK_EQ(result.status, 1);
    CHECK(!harness::exists("out"));
  }
}

TEST("damaged CPIO archives extract nothing") {
  Sandbox sandbox;
  const std::string good = makeCpio({{"a", "first", File}});

  for (const std::string &bytes :
       {good.substr(0, 90), std::string("junk"), std::string()}) {
    harness::write("a.cpio", bytes);
    const harness::Result result = harness::run({"-x", "a.cpio", "out"});
    CHECK_EQ(result.status, 1);
    CHECK(result.err.find("cpio read error") != std::string::npos);
    CHECK(!harness::exists("out"));
  }
}

TEST("several archives, the standard input and a target that is a file") {
  Sandbox sandbox;
  harness::write("one.zip",
                 makeZip({{"a", "1", File}, {"same", "1", File}}));
  harness::write("two.zip", makeZip({{"same", "2", File}}));
  harness::fail({"-x", "-k", "one.zip", "nope.zip", "two.zip", "out"},
                "ditto: nope.zip: No such file or directory\n");
  CHECK_EQ(harness::tree("out"), "a same");
  CHECK_EQ(harness::read("out/same"), "2");

  const harness::Result result = harness::run(
      {"-x", "-", "in"}, makeCpio({{"f", "from stdin", File}}));
  CHECK_EQ(result.err, "");
  CHECK_EQ(harness::read("in/f"), "from stdin");
  harness::fail({"-x", "-k", "one.zip", "two.zip"},
                "ditto: two.zip: Not a directory\n");
  CHECK_EQ(harness::read("two.zip").substr(0, 2), "PK");
}

// An archive in its own destination is not replaced by its entries.
TEST("no entry replaces an archive of the command line") {
  Sandbox sandbox;
  harness::write("out/one.zip", makeZip({{"two.zip", "bad", File}}));
  const std::string two = makeZip({{"f", "2", File}});
  harness::write("out/two.zip", two);
  const harness::Result result = harness::run(
      {"-x", "-k", "out/one.zip", "out/two.zip", "out"});
  CHECK_EQ(result.status, 1);
  CHECK(harness::read("out/two.zip") == two);
  CHECK_EQ(harness::read("out/f"), "2");
}

TEST("AppleDouble files only of entries of the same archive") {
  Sandbox sandbox;

  harness::write("probe", "");

  if (!harness::setAttribute("probe", "user.a", "1"))
    SKIP("no extended attributes here");

  std::vector<uint8_t> bytes;
  std::string error;
  platform::Attribute attribute;
  attribute.name = "user.x";
  attribute.data = {'y'};
  REQUIRE(archive::writeAppleDouble({attribute}, bytes, error));
  const std::string appleDouble(bytes.begin(), bytes.end());
  const std::vector<Entry> entries = {
      {"f", "f", File},
      {"d/", "", Dir},
      {"d/g", "g", 0100444},
      {"__MACOSX/", "", Dir},
      {"__MACOSX/._f", appleDouble, File},
      {"__MACOSX/d/", "", Dir},
      {"__MACOSX/d/._g", appleDouble, File},
      {"._d", appleDouble, File},
      // Without an owner in the archive, and one that is no AppleDouble.
      {"._report", appleDouble, File},
      {"._x", "text", File},
      {"x", "x", File},
  };

  for (bool zip : {false, true}) {
    ut::Context context(zip ? "zip" : "cpio");
    const std::string out = zip ? "zip" : "cpio";
    harness::write(out + "/report", "there before");
    harness::write("a", zip ? makeZip(entries) : makeCpio(entries));
    harness::succeed(extractArgs(zip, "a", out));
    CHECK_EQ(harness::tree(out), "._report ._x d/ d/g f report x");
    CHECK_EQ(harness::attributes(out + "/f"), "user.x=y");
    CHECK_EQ(harness::attributes(out + "/d"), "user.x=y");
    CHECK_EQ(harness::attributes(out + "/d/g"), "user.x=y");
    CHECK_EQ(harness::attributes(out + "/report"), "");
    CHECK_EQ(harness::modeOf(out + "/d/g"), 0444u);

    // --norsrc keeps them as files.
    std::vector<std::string> args = extractArgs(zip, "a", out + "-raw");
    args.push_back("--norsrc");
    harness::succeed(args);
    CHECK_EQ(harness::tree(out + "-raw"),
             "._d ._report ._x __MACOSX/ __MACOSX/._f __MACOSX/d/ "
             "__MACOSX/d/._g d/ d/g f x");
  }

  // An owner that is a link: the file stays.
  const std::vector<Entry> linked = {{"l", "f", Link},
                                     {"._l", appleDouble, File}};
  harness::write("b", makeZip(linked));
  harness::succeed({"-x", "-k", "b", "linked"});
  CHECK_EQ(harness::tree("linked"), "._l l@");
}

// The second name of a file is made at the end: until then an old file there
// keeps its attributes, which another name outside may share.
TEST("attributes of hard links do not reach the replaced file") {
  Sandbox sandbox;
  makeSentinels();

  if (!harness::setAttribute("out/sentinel", "user.old", "1"))
    SKIP("no extended attributes here");

  harness::write("src/a", "new");
  harness::makeHardLink("src/a", "src/b");
  REQUIRE(harness::setAttribute("src/a", "user.a", "1"));
  harness::succeed({"-c", "src", "a.cpio"});
  harness::makeHardLink("out/sentinel", "out/target/b");
  harness::makeHardLink("out/sentinel", "out/target/a2");
  harness::succeed({"-x", "a.cpio", "out/target"});
  CHECK_EQ(harness::attributes("out/sentinel"), "user.old=1");
  CHECK_EQ(harness::read("out/sentinel"), "safe");
  CHECK_EQ(harness::attributes("out/target/b"), "user.a=1");
  CHECK(harness::sameFile("out/target/a", "out/target/b"));
}
