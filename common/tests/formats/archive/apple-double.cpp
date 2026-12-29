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


#include <cstdlib>

#include "common/formats/archive/apple-double.h"
#include "test-framework/test.h"

namespace {

// The "._" files that pkgbuild of macOS 27 put into a package.
const char *const ResourceForkFile =
    "00051607000200004d6163204f532058202020202020202000020000000900000032"
    "00000046000000020000007800000004544558540000000000000000000000000000"
    "00000000000000000000000000000000415454520000000000000078000000780000"
    "00000000000000000000000000000000000052535243";
const char *const AttributeFile =
    "00051607000200004d6163204f532058202020202020202000020000000900000032"
    "00000066000000020000009800000000000000000000000000000000000000000000"
    "00000000000000000000000000000000415454520000000000000098000000940000"
    "000400000000000000000000000000000001000000940000000400000e636f6d2e65"
    "78616d706c652e730000000076616c53";

std::vector<uint8_t> bytes(const std::string &hex) {
  std::vector<uint8_t> out;

  for (size_t i = 0; i + 1 < hex.size(); i += 2)
    out.push_back(static_cast<uint8_t>(
        std::strtoul(hex.substr(i, 2).c_str(), nullptr, 16)));

  return out;
}

std::string text(const platform::Attribute &attribute) {
  return std::string(attribute.data.begin(), attribute.data.end());
}

} // unnamed namespace

TEST("AppleDouble: the attributes, Finder information and resource fork") {
  std::vector<platform::Attribute> attributes;
  REQUIRE(archive::parseAppleDouble(bytes(AttributeFile), attributes));
  REQUIRE(attributes.size() == 1);
  CHECK_EQ(attributes[0].name, "com.example.s");
  CHECK_EQ(text(attributes[0]), "valS");

  REQUIRE(archive::parseAppleDouble(bytes(ResourceForkFile), attributes));
  REQUIRE(attributes.size() == 2);
  CHECK_EQ(attributes[0].name, "com.apple.FinderInfo");
  CHECK_EQ(text(attributes[0]), "TEXT" + std::string(28, '\0'));
  CHECK_EQ(attributes[1].name, "com.apple.ResourceFork");
  CHECK_EQ(text(attributes[1]), "RSRC");
}

TEST("AppleDouble: other files and cut-off ones are refused") {
  std::vector<platform::Attribute> attributes;
  CHECK(!archive::parseAppleDouble(bytes("00051600"), attributes));
  CHECK(!archive::parseAppleDouble(std::vector<uint8_t>(), attributes));
  const std::vector<uint8_t> whole = bytes(AttributeFile);

  // The value is at the end.
  for (size_t length = 0; length < whole.size(); ++length) {
    const std::vector<uint8_t> cut(whole.begin(), whole.begin() + length);
    CHECK(!archive::parseAppleDouble(cut, attributes));
  }
}

TEST("AppleDouble: attributes that share their bytes are refused") {
  const std::vector<uint8_t> whole = bytes(AttributeFile);
  std::vector<platform::Attribute> attributes;
  const size_t count = 119; // the low byte of the number of attributes
  const size_t first = 120;
  REQUIRE(whole[count] == 1);

  // The same attribute 'copies' times, all with the value of the first.
  const auto repeat = [&](size_t copies) {
    std::vector<uint8_t> data(whole.begin(), whole.begin() + first);
    data[count] = static_cast<uint8_t>(copies);

    for (size_t i = 0; i < copies; ++i)
      data.insert(data.end(), whole.begin() + first, whole.end() - 4);

    // A value of 100 bytes behind the last attribute.
    const size_t value = data.size();
    data.insert(data.end(), 100, 'v');

    for (size_t i = 0; i < copies; ++i) {
      uint8_t *attribute = data.data() + first + i * (value - first) / copies;
      attribute[3] = static_cast<uint8_t>(value);
      attribute[7] = 100;
    }

    return data;
  };

  REQUIRE(archive::parseAppleDouble(repeat(1), attributes));
  REQUIRE(attributes.size() == 1);
  CHECK_EQ(text(attributes[0]), std::string(100, 'v'));
  CHECK(!archive::parseAppleDouble(repeat(4), attributes));

  // Many resource fork entries for the same bytes.
  std::vector<uint8_t> forks = bytes("0005160700020000"
                                     "00000000000000000000000000000000"
                                     "0003");

  for (int i = 0; i < 3; ++i) {
    const std::vector<uint8_t> entry = bytes("000000020000003e00000064");
    forks.insert(forks.end(), entry.begin(), entry.end());
  }

  forks.insert(forks.end(), 100, 'r');
  CHECK(!archive::parseAppleDouble(forks, attributes));
  forks[25] = 1;
  REQUIRE(archive::parseAppleDouble(forks, attributes));
  CHECK_EQ(text(attributes[0]), std::string(100, 'r'));
}

TEST("AppleDouble: the writer gives the bytes of pkgbuild") {
  // Also of macOS 27: three attributes, one of them empty.
  const std::string three =
      "00051607000200004d6163204f532058202020202020202000020000000900000032"
      "0000008200000002000000b400000000000000000000000000000000000000000000"
      "000000000000000000000000000000004154545200000000000000b4000000ac0000"
      "0008000000000000000000000000000000030000000000000000000006656d707479"
      "00000000000000ac000000020000036b31000000000000ae000000060000036b3200"
      "0000763176616c756532";

  for (const std::string &expected :
       {std::string(AttributeFile), std::string(ResourceForkFile), three}) {
    std::vector<platform::Attribute> attributes;
    REQUIRE(archive::parseAppleDouble(bytes(expected), attributes));

    // The reader leaves out what is empty.
    if (expected == three) {
      platform::Attribute empty;
      empty.name = "empty";

      if (attributes.front().name != "empty")
        attributes.insert(attributes.begin(), empty);
    }

    std::vector<uint8_t> written;
    std::string error;
    REQUIRE(archive::writeAppleDouble(attributes, written, error));
    CHECK(written == bytes(expected));
  }
}

TEST("AppleDouble: the writer refuses what the format cannot hold") {
  std::vector<platform::Attribute> attributes(1);
  attributes[0].name = "com.apple.FinderInfo";
  attributes[0].data.resize(31);
  std::vector<uint8_t> written;
  std::string error;
  CHECK(!archive::writeAppleDouble(attributes, written, error));
  CHECK_EQ(error, "com.apple.FinderInfo does not have 32 bytes");
  attributes[0].name = std::string(127, 'n');
  CHECK(archive::writeAppleDouble(attributes, written, error));
  attributes[0].name += 'n';
  CHECK(!archive::writeAppleDouble(attributes, written, error));
}

TEST("AppleDouble: the form of com.apple.quarantine") {
  std::vector<platform::Attribute> attributes(2);
  attributes[0].name = "com.apple.quarantine";
  attributes[0].data = {'0', '0', '8', '1', ';'};
  attributes[1].name = "com.example.a";
  attributes[1].data = {'v'};

  // Twice does no harm.
  for (int i = 0; i < 2; i++) {
    archive::encodeQuarantine(attributes);
    CHECK_EQ(text(attributes[0]), std::string("q/0081;\0", 8));
    CHECK_EQ(text(attributes[1]), "v");
  }

  for (int i = 0; i < 2; i++) {
    archive::decodeQuarantine(attributes);
    CHECK_EQ(text(attributes[0]), "0081;");
    CHECK_EQ(text(attributes[1]), "v");
  }
}
