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


// Header maps (base/hmap/hmap.h). A Python script that follows Clang's
// reader (clang/lib/Lex/HeaderMap.cpp) checks the written files
// independently.

#include <algorithm>
#include <string>
#include <utility>
#include <vector>

#include "common/base/hmap/hmap.h"
#include "common/tests/harness/python.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

// Looks up each key given after the file name as Clang does and prints
// "key=path" or "key=-", after a line with the header fields.
const char *const ClangLookup = R"PY(
import struct, sys
data = open(sys.argv[1], 'rb').read()
magic, version, reserved, strings, count, buckets, maxlen = \
    struct.unpack_from('<IHHIIII', data, 0)
assert magic == 0x686d6170 and version == 1 and reserved == 0
assert buckets & (buckets - 1) == 0
print('entries=%d buckets=%d maxlen=%d strings=%d' %
      (count, buckets, maxlen, strings))
def string(offset):
    start = strings + offset
    return data[start:data.index(b'\0', start)].decode()
def hash_key(key):
    return sum(ord(c.lower()) * 13 for c in key) & 0xffffffff
for key in sys.argv[2:]:
    bucket = hash_key(key) & (buckets - 1)
    result = '-'
    for _ in range(buckets):
        k, p, s = struct.unpack_from('<III', data, 24 + 12 * bucket)
        if k == 0:
            break
        if string(k).lower() == key.lower():
            result = string(p) + string(s)
            break
        bucket = (bucket + 1) & (buckets - 1)
    print('%s=%s' % (key, result))
)PY";

hmap::Entry entry(const std::string &key, const std::string &prefix,
                  const std::string &suffix) {
  hmap::Entry e;
  e.key = key;
  e.prefix = prefix;
  e.suffix = suffix;
  return e;
}

std::string fromHex(const std::string &hex) {
  std::string bytes;

  for (size_t i = 0; i + 1 < hex.size(); i += 2)
    bytes += static_cast<char>(std::stoi(hex.substr(i, 2), nullptr, 16));

  return bytes;
}

} // unnamed namespace

TEST("the hash of a key ignores ASCII case") {
  CHECK_EQ(hmap::hashKey(""), 0u);
  CHECK_EQ(hmap::hashKey("a"), 97u * 13);
  CHECK_EQ(hmap::hashKey("A.h"), (97u + 46 + 104) * 13);
  CHECK_EQ(hmap::hashKey("Foo/Bar.h"), hmap::hashKey("foo/bar.h"));
}

TEST("the number of buckets") {
  // Measured with hmap-count and hmap-count2 (1 to 12, 13 to 42, 44 to 80
  // and 100 public headers); 43 is not measured.
  const struct {
    size_t entries;
    uint32_t buckets;
  } rows[] = {{0, 8},    {1, 8},    {5, 8},    {6, 16},   {7, 16},
              {8, 32},   {12, 32},  {13, 64},  {22, 64},  {23, 128},
              {42, 128}, {44, 256}, {78, 256}, {80, 256}, {100, 512}};

  for (const auto &row : rows) {
    ut::Context context(std::to_string(row.entries) + " entries");
    CHECK_EQ(hmap::getBucketCount(row.entries), row.buckets);
  }
}

TEST("the count field of the header") {
  // Measured: 6 entries in 16 buckets have 9, 7 have 10, 8 in 32 have 17,
  // 78 in 256 have 163, 100 in 512 have 271.
  CHECK_EQ(hmap::getCountField(0, 8), 0u);
  CHECK_EQ(hmap::getCountField(5, 8), 5u);
  CHECK_EQ(hmap::getCountField(6, 16), 9u);
  CHECK_EQ(hmap::getCountField(7, 16), 10u);
  CHECK_EQ(hmap::getCountField(8, 32), 17u);
  CHECK_EQ(hmap::getCountField(22, 64), 42u);
  CHECK_EQ(hmap::getCountField(42, 128), 84u);
  CHECK_EQ(hmap::getCountField(78, 256), 163u);
  CHECK_EQ(hmap::getCountField(100, 512), 271u);
}

TEST("the layout of a header map with one entry") {
  const std::string data =
      hmap::write({entry("a.h", "/src/", "a.h")});
  std::string expected;
  // header: magic 0x686d6170 in little-endian order, version, reserved,
  // strings at 24 + 8 * 12 = 120, one entry, eight buckets, 0 for the
  // longest value
  expected += std::string("pamh\x01\x00\x00\x00", 8);
  expected += std::string("\x78\x00\x00\x00\x01\x00\x00\x00", 8);
  expected += std::string("\x08\x00\x00\x00\x00\x00\x00\x00", 8);
  // "a.h" hashes to (97 + 46 + 104) * 13 = 3211, bucket 3211 & 7 = 3
  expected += std::string(3 * 12, '\0');
  expected += std::string("\x01\x00\x00\x00\x05\x00\x00\x00"
                          "\x01\x00\x00\x00", 12);
  expected += std::string(4 * 12, '\0');
  expected += std::string("\0a.h\0/src/\0", 11);
  CHECK_EQ(ut::quoteBytes(data), ut::quoteBytes(expected));
}

// The bytes of tool-project-headers.hmap that Xcode 26.6 wrote for the
// tool project. The user name in the paths is replaced by one of the same
// length.
TEST("a header map as Xcode writes it") {
  const std::string prefix = "/Users/tester/oc-xcodebuild.noindex/projects/"
                             "tool/";
  std::string expected = std::string("pamh\x01\x00\x00\x00"
                                     "\x78\x00\x00\x00\x01\x00\x00\x00"
                                     "\x08\x00\x00\x00\x00\x00\x00\x00",
                                     24);
  expected += std::string(4 * 12, '\0');
  expected += std::string("\x01\x00\x00\x00\x0b\x00\x00\x00"
                          "\x01\x00\x00\x00",
                          12);
  expected += std::string(3 * 12, '\0');
  expected += std::string("\0version.h\0", 11) + prefix + std::string(1, '\0');

  CHECK_EQ(ut::quoteBytes(hmap::write({entry("version.h", prefix,
                                             "version.h")})),
           ut::quoteBytes(expected));
  CHECK_EQ(ut::quoteBytes(hmap::write({})),
           ut::quoteBytes(std::string("pamh\x01\x00\x00\x00"
                                      "\x78\x00\x00\x00\x00\x00\x00\x00"
                                      "\x08\x00\x00\x00\x00\x00\x00\x00",
                                      24) +
                          std::string(8 * 12 + 1, '\0')));
}

// The seven entries of HM-own-target-headers.hmap of the header-maps
// project, as Xcode 26.6 wrote them: 16 buckets, with the bucket table and
// the strings in this order, and 10 in the count field.
TEST("a header map with seven entries has sixteen buckets") {
  const std::string dir = "/Users/tester/oc-xcodebuild.noindex/projects/"
                          "header-maps/Sources/";
  const std::vector<hmap::Entry> entries = {
      entry("Widget.h", "HM/", "Widget.h"),
      entry("HM.h", "HM/", "HM.h"),
      entry("HMPrivate.h", "HM/", "HMPrivate.h"),
      entry("Detail.h", dir + "Core/", "Detail.h"),
      entry("HM/Detail.h", dir + "Core/", "Detail.h"),
      entry("Helper.h", dir + "Util/", "Helper.h"),
      entry("HM/Helper.h", dir + "Util/", "Helper.h")};
  const std::string data = hmap::write(entries);
  const std::string expectedAfterCount =
      "10000000000000007b000000840000007b000000000000000000000000000000"
      "010000000a00000001000000cb000000840000007b0000000000000000000000"
      "000000001f000000280000001f00000000000000000000000000000000000000"
      "00000000000000000000000000000000000000006f000000280000001f000000"
      "0000000000000000000000000000000000000000000000000000000000000000"
      "00000000000000000000000000000000130000000a000000130000000e000000"
      "0a0000000e000000005769646765742e6800484d2f00484d2e6800484d507269"
      "766174652e680044657461696c2e68002f55736572732f7465737465722f6f63"
      "2d78636f64656275696c642e6e6f696e6465782f70726f6a656374732f686561"
      "6465722d6d6170732f536f75726365732f436f72652f00484d2f44657461696c"
      "2e680048656c7065722e68002f55736572732f7465737465722f6f632d78636f"
      "64656275696c642e6e6f696e6465782f70726f6a656374732f6865616465722d"
      "6d6170732f536f75726365732f5574696c2f00484d2f48656c7065722e6800";
  REQUIRE(data.size() == 16 + expectedAfterCount.size() / 2);
  CHECK_EQ(ut::quoteBytes(data.substr(0, 16)),
           ut::quoteBytes(std::string("pamh\x01\x00\x00\x00\xd8\x00\x00\x00"
                                      "\x0a\x00\x00\x00",
                                      16)));
  CHECK_EQ(ut::quoteBytes(data.substr(16)),
           ut::quoteBytes(fromHex(expectedAfterCount)));
}

TEST("colliding entries keep the places of a growing table") {
  // Zulu-all-target-headers.hmap of hmap-order: Xcode put Mike/Mike2.h
  // before Alpha/Alpha2.h (both hash to bucket 7), because the table grew
  // from 8 to 16 buckets with the sixth entry and moved Mike/Mike2.h first.
  std::vector<hmap::Entry> entries;

  for (const char *name : {"Alpha", "Mike", "Zulu"}) {
    for (const char *number : {"1", "2"}) {
      const std::string file = std::string(name) + number + ".h";
      entries.push_back(entry(std::string(name) + "/" + file, "/p/", file));
    }
  }

  std::vector<hmap::Entry> read;
  std::string error;
  const std::string data = hmap::write(entries);
  REQUIRE(hmap::read(data, read, error));
  std::string keys;

  for (const hmap::Entry &each : read)
    keys += " " + each.key;

  CHECK_EQ(keys, " Mike/Mike2.h Alpha/Alpha2.h Alpha/Alpha1.h Mike/Mike1.h "
                 "Zulu/Zulu2.h Zulu/Zulu1.h");
  CHECK_EQ(hmap::lookup(data, "Mike/Mike2.h"), "/p/Mike2.h");
  // The strings are in the order of the entries.
  CHECK_EQ(data.substr(24 + 16 * 12, 16), std::string("\0Alpha/Alpha1.h", 16));
}

TEST("written maps read back") {
  std::vector<hmap::Entry> entries = {
      entry("util.h", "/p/src/util/", "util.h"),
      entry("Model/util.h", "/p/src/util/", "util.h"),
      entry("main.h", "/p/src/", "main.h"),
      entry("UTIL.H", "/other/", "UTIL.H"),
  };

  std::vector<hmap::Entry> read;
  std::string error;
  REQUIRE(hmap::read(hmap::write(entries), read, error));
  REQUIRE(read.size() == 3u);

  std::vector<std::string> keys;
  for (const hmap::Entry &e : read)
    keys.push_back(e.key + "=" + e.prefix + e.suffix);

  CHECK(std::find(keys.begin(), keys.end(), "util.h=/p/src/util/util.h") !=
        keys.end());
  CHECK(std::find(keys.begin(), keys.end(),
                  "Model/util.h=/p/src/util/util.h") != keys.end());
  CHECK(std::find(keys.begin(), keys.end(), "main.h=/p/src/main.h") !=
        keys.end());
}

TEST("lookups ignore ASCII case and follow collisions") {
  // "ab" and "ba" have the same hash.
  const std::string data = hmap::write(
      {entry("ab", "/1/", "ab"), entry("ba", "/2/", "ba"),
       entry("Name/x.h", "/3/", "x.h")});
  CHECK_EQ(hmap::lookup(data, "ab"), "/1/ab");
  CHECK_EQ(hmap::lookup(data, "BA"), "/2/ba");
  CHECK_EQ(hmap::lookup(data, "name/X.h"), "/3/x.h");
  CHECK_EQ(hmap::lookup(data, "x.h"), "");
  CHECK_EQ(hmap::lookup("junk", "x.h"), "");
}

TEST("Clang's lookup finds the written entries") {
  std::vector<hmap::Entry> entries;

  for (int i = 0; i < 40; ++i) {
    const std::string name = "h" + std::to_string(i) + ".h";
    entries.push_back(entry(name, "/dir" + std::to_string(i % 3) + "/",
                            name));
    entries.push_back(entry("Lib/" + name, "/dir/", name));
  }

  const std::string path = ut::tmpDir() + "/t.hmap";
  REQUIRE(ut::writeFile(path, hmap::write(entries)));
  const ut::RunResult result = harness::runPython(
      ClangLookup, {path, "h0.h", "H17.H", "lib/h39.h", "h40.h", "Lib/"});
  CHECK_EQ(result.out,
           "entries=165 buckets=256 maxlen=0 strings=3096\n"
           "h0.h=/dir0/h0.h\n"
           "H17.H=/dir2/h17.h\n"
           "lib/h39.h=/dir/h39.h\n"
           "h40.h=-\n"
           "Lib/=-\n");
}

TEST("maps of the other byte order are read") {
  std::string data = hmap::write({entry("a.h", "/src/", "a.h")});

  // Swap every 32-bit field of the header and the buckets, and the
  // version and reserved fields.
  for (size_t offset = 0; offset < 120; offset += 4) {
    if (offset == 4) {
      std::swap(data[4], data[5]);
      std::swap(data[6], data[7]);
      continue;
    }

    std::swap(data[offset], data[offset + 3]);
    std::swap(data[offset + 1], data[offset + 2]);
  }

  std::vector<hmap::Entry> read;
  std::string error;
  REQUIRE(hmap::read(data, read, error));
  REQUIRE(read.size() == 1u);
  CHECK_EQ(read[0].prefix + read[0].suffix, "/src/a.h");
  CHECK_EQ(hmap::lookup(data, "A.h"), "/src/a.h");
}

TEST("damaged header maps") {
  const std::string good = hmap::write({entry("a.h", "/src/", "a.h")});
  std::vector<hmap::Entry> read;
  std::string error;

  CHECK(!hmap::read("pamh", read, error));
  CHECK_EQ(error, "too short for a header map");
  CHECK(!hmap::read(std::string(24, 'x'), read, error));
  CHECK_EQ(error, "not a header map");

  std::string bad = good;
  bad[4] = 2;
  CHECK(!hmap::read(bad, read, error));
  CHECK_EQ(error, "unknown header map version 2");

  bad = good;
  bad[16] = 6;
  CHECK(!hmap::read(bad, read, error));
  CHECK_EQ(error, "the number of buckets is not a power of two");

  bad = good;
  bad[16] = 0;
  bad[17] = 1;
  CHECK(!hmap::read(bad, read, error));
  CHECK_EQ(error, "the buckets do not fit into the file");

  bad = good;
  bad[9] = 1;
  CHECK(!hmap::read(bad, read, error));
  CHECK_EQ(error, "the string table is outside of the file");

  bad = good.substr(0, good.size() - 1);
  CHECK(!hmap::read(bad, read, error));
  CHECK_EQ(error, "a string of bucket 3 is outside of the file");
  CHECK(read.empty());
}
