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

// The NIBArchive container (formats/resources/nib-archive.h). The archives
// are written byte by byte after the description of the format in the header.

#include <cfloat>
#include <cmath>
#include <limits>
#include <string>

#include "common/formats/resources/nib-archive.h"
#include "test-framework/test.h"

namespace {

using resources::NibArchive;

util::Bytes fromHex(const std::string &text) {
  std::string digits;
  for (const char c : text)
    if (c != ' ')
      digits += c;
  util::Bytes bytes;
  REQUIRE(util::fromHex(digits, bytes));
  return bytes;
}

util::Bytes header(const std::string &counts) {
  util::Bytes bytes = util::toBytes("NIBArchive");
  util::append(bytes, fromHex("01000000 0a000000" + counts));
  return bytes;
}

// Two objects, one value of each type, a fallback class and the trailer of
// UIKit. The counts and offsets: 2 objects at 50, 2 keys at 56, 11 values at
// 60, 2 classes at 117.
const char *const Counts = "02000000 32000000 02000000 38000000"
                           "0b000000 3c000000 02000000 75000000";
const char *const Objects = "80 80 8b   81 80 80";
const char *const Keys = "81 61   81 62";
const char *const Values =
    "80 00 05"
    "80 01 0001"
    "80 02 00000100"
    "80 03 ffffffffffffffff"
    "81 04"
    "81 05"
    "81 06 0000803f"
    "81 07 000000000000f0bf"
    "81 08 83 616263"
    "81 09"
    "81 0a 01000000";
const char *const Classes = "82 81 01000000 4100   88 80 4e53436f6c6f7200";
const char *const Trailer = "4c4e4500";

util::Bytes sample() {
  util::Bytes bytes = header(Counts);
  for (const char *part : {Objects, Keys, Values, Classes, Trailer})
    util::append(bytes, fromHex(part));
  return bytes;
}

// The error of an archive that is refused; "" if it is read.
std::string parseError(const util::Bytes &bytes) {
  NibArchive archive;
  std::string error;
  return resources::parseNibArchive(bytes, archive, error) ? "" : error;
}

// The sample with the bytes 'from' (which occur once) replaced.
util::Bytes change(const std::string &from, const std::string &to) {
  const std::string all = util::toString(sample());
  const std::string old = util::toString(fromHex(from));
  const size_t at = all.find(old);
  REQUIRE(at != std::string::npos);
  REQUIRE(all.find(old, at + 1) == std::string::npos);
  return util::toBytes(all.substr(0, at) + util::toString(fromHex(to)) +
                       all.substr(at + old.size()));
}

std::string writeError(const NibArchive &archive) {
  util::Bytes bytes;
  std::string error;
  return resources::writeNibArchive(archive, bytes, error) ? "" : error;
}

NibArchive parseSample() {
  NibArchive archive;
  std::string error;
  REQUIRE(resources::parseNibArchive(sample(), archive, error));
  return archive;
}

} // unnamed namespace

TEST("an archive with every type of value is read and written again") {
  const NibArchive archive = parseSample();

  REQUIRE(archive.classes.size() == 2);
  CHECK_EQ(archive.classes[0].name, "A");
  CHECK(archive.classes[0].fallbacks == std::vector<uint32_t>{1});
  CHECK_EQ(archive.classes[1].name, "NSColor");
  CHECK(archive.keys == (std::vector<std::string>{"a", "b"}));
  REQUIRE(archive.objects.size() == 2);
  CHECK_EQ(archive.objects[1].classIndex, 1u);
  CHECK(archive.objects[1].values.empty());

  const std::vector<NibArchive::Value> &values = archive.objects[0].values;
  REQUIRE(values.size() == 11);
  for (size_t i = 0; i < values.size(); ++i)
    CHECK_EQ(static_cast<size_t>(values[i].type), i);
  CHECK_EQ(values[0].integer, 5);
  CHECK_EQ(values[1].integer, 256);
  CHECK_EQ(values[2].integer, 65536);
  CHECK_EQ(values[3].integer, -1);
  CHECK_EQ(values[6].number, 1.0);
  CHECK_EQ(values[7].number, -1.0);
  CHECK_EQ(util::toString(values[8].data), "abc");
  CHECK_EQ(values[10].integer, 1);
  CHECK(archive.trailer == fromHex(Trailer));

  util::Bytes bytes;
  std::string error;
  REQUIRE(resources::writeNibArchive(archive, bytes, error));
  CHECK_EQ(util::toHex(bytes), util::toHex(sample()));
}

TEST("an empty archive is a header") {
  const util::Bytes bytes = header("00000000 32000000 00000000 32000000"
                                   "00000000 32000000 00000000 32000000");
  NibArchive archive;
  std::string error;
  REQUIRE(resources::parseNibArchive(bytes, archive, error));
  CHECK(archive.objects.empty());

  util::Bytes written;
  REQUIRE(resources::writeNibArchive(archive, written, error));
  CHECK_EQ(util::toHex(written), util::toHex(bytes));
}

TEST("a number of more than 7 bits takes more bytes") {
  NibArchive archive;
  archive.keys.assign(1, std::string(200, 'k'));
  util::Bytes bytes;
  std::string error;
  REQUIRE(resources::writeNibArchive(archive, bytes, error));
  // 200 = 72 + 1 * 128
  CHECK_EQ(util::toHex(bytes.data() + 50, 2), "4881");
  CHECK_EQ(parseError(bytes), "");
}

TEST("every shortened archive is refused") {
  const util::Bytes all = sample();
  for (size_t size = 0; size < all.size(); ++size) {
    // Without the whole trailer it is an archive of AppKit.
    const bool valid = size == all.size() - 4;
    const util::Bytes bytes(all.begin(), all.begin() + size);
    if (parseError(bytes).empty() != valid)
      FAIL("size " + std::to_string(size));
  }
}

TEST("damaged archives are refused") {
  CHECK_EQ(parseError(util::toBytes(std::string(60, 'x'))),
           "not a NIB archive");
  CHECK_EQ(parseError(change("01000000 0a000000", "02000000 0a000000")),
           "unknown version of the NIB archive");
  CHECK_EQ(parseError(change("01000000 0a000000", "01000000 0b000000")),
           "unknown version of the NIB archive");
  // A gap in front of the objects, and counts that do not fit.
  CHECK_EQ(parseError(change("02000000 32000000", "02000000 33000000")),
           "wrong count or offset of the objects");
  CHECK_EQ(parseError(change("02000000 32000000", "ffffffff 32000000")),
           "wrong count or offset of the objects");
  CHECK_EQ(parseError(change("02000000 38000000", "ffffffff 38000000")),
           "wrong count or offset of the keys");
  CHECK_EQ(parseError(change("0b000000 3c000000", "ffffffff 3c000000")),
           "wrong count or offset of the values");
  CHECK_EQ(parseError(change("02000000 75000000", "ffffffff 75000000")),
           "wrong count or offset of the classes");
  CHECK_EQ(parseError(change("0b000000 3c000000", "0a000000 3c000000")),
           "values out of the order of the objects");
  CHECK_EQ(parseError(change("80 80 8b", "80 81 8b")),
           "values out of the order of the objects");
  // An object without values has 0 as its first one.
  CHECK_EQ(parseError(change("81 80 80", "81 8b 80")),
           "values out of the order of the objects");
  CHECK_EQ(parseError(change("80 80 8b", "80 80 8a")),
           "values that belong to no object");
  CHECK_EQ(parseError(change("80 80 8b", "82 80 8b")),
           "class index out of range");
  CHECK_EQ(parseError(change("80 80 8b", "00 80 8b")), "damaged object");
}

TEST("damaged values and classes are refused") {
  CHECK_EQ(parseError(change("80 00 05", "82 00 05")),
           "key index out of range");
  CHECK_EQ(parseError(change("80 00 05", "80 0b 05")), "unknown value type");
  CHECK_EQ(parseError(change("81 0a 01000000", "81 0a 02000000")),
           "object index out of range");
  CHECK_EQ(parseError(change("81 08 83", "81 08 ff")), "damaged data value");
  // A signaling NaN would change when it is widened to a double.
  CHECK_EQ(parseError(change("81 06 0000803f", "81 06 0100807f")),
           "float that cannot be kept");
  CHECK_EQ(parseError(change("82 81 01000000", "82 81 02000000")),
           "fallback class out of range");
  CHECK_EQ(parseError(change("4100", "0000")), "damaged class name");
  CHECK_EQ(parseError(change("4100", "4141")), "damaged class name");
  CHECK_EQ(parseError(change("4c4e4500", "4c4e4501")),
           "unknown data after the classes");
}

TEST("a number with a needless byte is refused") {
  // The key index 0 as 00 80 instead of 80, which moves what follows.
  util::Bytes bytes = header("00000000 32000000 01000000 32000000"
                             "00000000 35000000 00000000 35000000");
  util::append(bytes, fromHex("01 80 61"));
  CHECK_EQ(parseError(bytes), "damaged key");
}

TEST("a number of more than 32 bits is refused") {
  util::Bytes bytes = header("00000000 32000000 01000000 32000000"
                             "00000000 38000000 00000000 38000000");
  util::append(bytes, fromHex("7f7f7f7f 7f81"));
  CHECK_EQ(parseError(bytes), "damaged key");
}

TEST("an archive that does not fit the format is not written") {
  NibArchive archive = parseSample();
  archive.objects[0].classIndex = 2;
  CHECK_EQ(writeError(archive), "class index out of range");

  archive = parseSample();
  archive.objects[0].values[0].key = 2;
  CHECK_EQ(writeError(archive), "key index out of range");

  archive = parseSample();
  archive.objects[0].values[10].integer = 2;
  CHECK_EQ(writeError(archive), "object index out of range");
  archive.objects[0].values[10].integer = -1;
  CHECK_EQ(writeError(archive), "object index out of range");

  archive = parseSample();
  archive.objects[0].values[0].integer = 128;
  CHECK_EQ(writeError(archive), "integer does not fit its type");
  archive.objects[0].values[0].integer = -128;
  CHECK_EQ(writeError(archive), "");

  archive = parseSample();
  archive.classes[0].fallbacks[0] = 2;
  CHECK_EQ(writeError(archive), "fallback class out of range");

  archive = parseSample();
  archive.classes[0].name = std::string("A\0B", 3);
  CHECK_EQ(writeError(archive), "bad class name");

  archive = parseSample();
  archive.trailer.pop_back();
  CHECK_EQ(writeError(archive), "unknown trailer");
}

TEST("each section must hold its entries before the next one") {
  // The counts fit the file, but not the sections: 3 objects in 6 bytes, 5
  // keys in 4 bytes and 30 values in 57 bytes.
  CHECK_EQ(parseError(change("02000000 32000000", "03000000 32000000")),
           "wrong count or offset of the objects");
  CHECK_EQ(parseError(change("02000000 38000000", "05000000 38000000")),
           "wrong count or offset of the keys");
  CHECK_EQ(parseError(change("0b000000 3c000000", "1e000000 3c000000")),
           "wrong count or offset of the values");
  CHECK_EQ(parseError(change("02000000 75000000", "0c000000 75000000")),
           "wrong count or offset of the classes");
  // The sections out of order or behind the end.
  CHECK_EQ(parseError(change("02000000 38000000", "02000000 31000000")),
           "wrong count or offset of the objects");
  CHECK_EQ(parseError(change("02000000 75000000", "02000000 ff000000")),
           "wrong count or offset of the values");
}

TEST("the entries of an archive have a limit") {
  // 2 objects, 2 keys, 11 values and 2 classes.
  NibArchive archive;
  std::string error;
  CHECK(resources::parseNibArchive(sample(), archive, error, 17));
  CHECK(!resources::parseNibArchive(sample(), archive, error, 16));
  CHECK_EQ(error, "too many entries in the NIB archive");
  CHECK(!resources::parseNibArchive(sample(), archive, error, 0));
}

TEST("a finite number that no float has is not written") {
  NibArchive archive = parseSample();
  NibArchive::Value *number = nullptr;
  for (NibArchive::Value &value : archive.objects[0].values)
    if (value.type == NibArchive::FLOAT)
      number = &value;
  REQUIRE(number);
  for (const double sign : {1.0, -1.0}) {
    number->number = sign * FLT_MAX;
    CHECK_EQ(writeError(archive), "");
    number->number = sign * std::nextafter(static_cast<double>(FLT_MAX), 1e300);
    CHECK_EQ(writeError(archive), "number too large for a float");
    number->number = sign * DBL_MAX;
    CHECK_EQ(writeError(archive), "number too large for a float");
    number->number = sign * std::numeric_limits<double>::infinity();
    CHECK_EQ(writeError(archive), "");
  }
}
