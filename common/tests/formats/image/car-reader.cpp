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

#include "common/formats/image/car-reader.h"

#include <random>
#include <string>
#include <utility>
#include <vector>

#include "common/base/util/bytes.h"
#include "common/formats/archive/bom-store.h"
#include "common/formats/archive/source.h"
#include "common/formats/compress/sink.h"
#include "common/formats/image/car-names.h"
#include "common/tests/harness/car-check.h"
#include "common/tests/harness/car-sample.h"
#include "common/tests/harness/mutate.h"
#include "test-framework/test.h"

using namespace image;

namespace {

// The error, or empty for a valid file.
std::string read(const util::Bytes &file, std::string *listing = nullptr) {
  const archive::MemorySource source(file);
  CarReader reader(source);
  std::string error, text;
  if (reader.open(error) && dumpCar(reader, text, error)) {
    if (listing)
      *listing = text;
    return "";
  }
  CHECK(!error.empty());
  CHECK(text.empty());
  return error;
}

const CarRendition &find(const CarReader &reader, uint16_t layout,
                         const char *name) {
  for (const CarRendition &rendition : reader.getRenditions())
    if (rendition.layout == layout && rendition.name == name)
      return rendition;
  FAIL(std::string("there is no rendition ") + name);
}

// The place of a block in the file.
size_t getOffset(const util::Bytes &file, uint32_t block) {
  return util::readBE32(&file[util::readBE32(&file[16]) + 4 + 8 * block]);
}

size_t findVariable(const util::Bytes &file, const std::string &name) {
  const archive::MemorySource source(file);
  archive::BomStoreReader store(source);
  std::string error;
  REQUIRE(store.open(16, error));
  return getOffset(file, store.findVariable(name));
}

// One bitmap with these pixels, which are not compressed.
util::Bytes makeRaw(uint32_t width, uint32_t height, const util::Bytes &pixels,
                    size_t &rendition) {
  CarWriter writer({CAR_MACOS, "12.0", "test", ""});
  std::string error;
  CHECK(writer.addBitmap("A", {{CAR_SCALE, 1}},
                         {"a.png", width, height, CAR_BGRA8, pixels,
                          CAR_ORIGINAL, CAR_UNCOMPRESSED},
                         error));
  compress::MemorySink sink;
  CHECK(writer.write(sink, error));
  const archive::MemorySource source(sink.bytes);
  CarReader reader(source);
  REQUIRE(reader.open(error));
  rendition = getOffset(sink.bytes, reader.getRenditions()[0].block);
  return sink.bytes;
}

} // unnamed namespace

TEST("the reader describes a catalog as the script does") {
  for (CarProfile profile : {CAR_MACOS, CAR_IOS, CAR_CATALYST}) {
    const util::Bytes file = harness::makeCarSample(profile);
    std::string listing;
    CHECK_EQ(read(file, &listing), "");
    const harness::CarCheck check = harness::checkCar(file);
    CHECK_EQ(check.error, "");
    CHECK_EQ(listing, check.listing);
    CHECK_CONTAINS(listing, " renditions=9 undecoded=0\n");
  }
}

TEST("the reader returns what the writer got") {
  const util::Bytes file = harness::makeCarSample(CAR_IOS);
  const archive::MemorySource source(file);
  CarReader reader(source);
  std::string error;
  REQUIRE(reader.open(error));
  CHECK_EQ(reader.getMetadata().platform, "ios");
  CHECK_EQ(reader.getMetadata().deploymentTarget, "12.0");
  CHECK_EQ(reader.getMetadata().producer, "sample 1");
  CHECK_EQ(reader.getMetadata().thinning, "");
  CHECK_EQ(reader.getAppearances().size(), 2u);
  CHECK_EQ(reader.getFacets().size(), 5u);
  CHECK_EQ(reader.getFacets()[2].name, "Folder/Gru\xcc\x88n");

  util::Bytes data;
  bool decoded = false;
  const auto load = [&](const CarRendition &rendition) {
    CHECK(reader.readData(rendition, data, decoded, error));
    CHECK(decoded);
  };
  const CarRendition &image = find(reader, 12, "image8.png");
  CHECK(image.key == (CarKey{{CAR_ELEMENT, 85},
                             {CAR_PART, 181},
                             {CAR_SCALE, 1},
                             {CAR_IDENTIFIER, hashCarName("Image")}}));
  CHECK_EQ(image.width, 8u);
  CHECK_EQ(image.format, "ARGB");
  load(image);
  CHECK(data == harness::makeCarBitmap(8, CAR_BGRA8, CAR_GZIP).pixels);
  load(find(reader, 12, "image4.png"));
  CHECK(data == harness::makeCarBitmap(4, CAR_RGBA_HALF, CAR_GZIP).pixels);

  const CarRendition &json = find(reader, 1000, "CoreStructuredImage");
  CHECK_EQ(json.type, "public.json");
  load(json);
  CHECK_EQ(util::toString(data), "{\"key\": 1}");

  const CarRendition &color = find(reader, 1009, "Folder/Gr\xc3\xbcn");
  CHECK_EQ(color.color.space, CAR_DISPLAY_P3);
  CHECK(color.color.components == (std::vector<double>{0, 1, 0, 1}));
  CHECK_EQ(color.color.systemName, "systemGreenColor");

  const CarRendition &sizes = find(reader, 1010, "AppIcon");
  REQUIRE(sizes.sizes.size() == 2);
  CHECK_EQ(sizes.sizes[1].width, 32u);
  CHECK_EQ(sizes.sizes[1].index, 2);
}

TEST("wrong fields of a catalog are refused") {
  const util::Bytes file = harness::makeCarSample(CAR_IOS);
  const archive::MemorySource source(file);
  CarReader reader(source);
  std::string error;
  REQUIRE(reader.open(error));
  const auto check = [&](size_t position, uint8_t value,
                         const std::string &expected) {
    util::Bytes changed = file;
    CHECK(changed[position] != value);
    changed[position] = value;
    CHECK_EQ(read(changed), expected);
  };

  const size_t header = findVariable(file, "CARHEADER");
  check(header, 'X', "invalid CARHEADER");
  check(header + 8, 16, "invalid CARHEADER");
  check(header + 16, 8,
        "RENDITIONS does not have the number of renditions in CARHEADER");
  check(header + 432, 1, "invalid CARHEADER");
  const size_t metadata = findVariable(file, "EXTENDED_METADATA");
  check(metadata + 516, 'x', "unknown platform of the catalog: xos");
  check(metadata + 515, 'x', "invalid EXTENDED_METADATA");
  const size_t format = findVariable(file, "KEYFORMAT");
  check(format + 8, 200, "invalid KEYFORMAT");
  check(format + 12, 13, "invalid KEYFORMAT"); // twice

  const CarRendition &image = find(reader, 12, "image8.png");
  const size_t start = getOffset(file, image.block);
  const size_t envelope = start + image.offset;
  const std::string where = "rendition image8.png: ";
  check(start, 'X', "invalid header of a rendition");
  check(start + 4, 2, where + "invalid header");
  check(start + 8, 1, where + "unknown flags");
  check(start + 12, 0, where + "invalid header of a bitmap");
  check(start + 20, 200, where + "invalid header of a bitmap");
  check(start + 24, 'X', where + "wrong pixel format");
  check(start + 36, 13, where + "unknown layout 13");
  check(start + 36, 9, where + "wrong pixel format");
  check(start + 167, 1, "invalid header of a rendition");
  check(start + 168, 1, where + "the lengths do not match");
  check(start + 184, 3, where + "wrong TLVs of a bitmap");
  check(start + 188, 255, where + "invalid TLVs");
  check(start + 192, 2, where + "wrong number of slices");
  check(envelope, 'X', where + "invalid envelope of the pixels");
  check(envelope + 4, 4, where + "unknown flags of the pixels");
  check(envelope + 4, 1, where + "the lengths of the pixels do not match");
  check(envelope + 4, 2, where + "transparent pixels in an opaque bitmap");
  check(envelope + 8, 0, where + "wrong number of pixels");
  check(envelope + 12, 0, where + "the lengths of the pixels do not match");
  // The number of bytes of a row is the last TLV.
  check(envelope - 4, 31, where + "the rows are too short");
  check(envelope - 4, 33, where + "wrong number of pixels");
  check(envelope - 1, 255, where + "the bitmap is too large");

  const CarRendition &color = find(reader, 1009, "Folder/Gr\xc3\xbcn");
  const size_t record = getOffset(file, color.block) + color.offset;
  const std::string invalid = "rendition Folder/Gr\xc3\xbcn: invalid color";
  check(record + 8, 7, invalid);
  check(record + 9, 0, invalid);
  check(record + 12, 2, invalid);
  check(record + 47, 0xbf, invalid); // an alpha of -1
  check(record + 56, 0, invalid);
  const CarRendition &sizes = find(reader, 1010, "AppIcon");
  const size_t list = getOffset(file, sizes.block) + sizes.offset;
  check(list + 8, 1, "rendition AppIcon: invalid icon sizes");
  check(list + 20, 2, "rendition AppIcon: invalid icon sizes");
  check(list + 20, 3, "the icons of AppIcon do not match its sizes");
  check(list + 12, 17, "the icons of AppIcon do not match its sizes");
  const CarRendition &data = find(reader, 1000, "CoreStructuredImage");
  const size_t content = getOffset(file, data.block) + data.offset;
  check(content + 8, 1,
        "rendition CoreStructuredImage: the length of the data does not match");
}

TEST("trees of a catalog that do not match its renditions are refused") {
  const util::Bytes file = harness::makeCarSample(CAR_IOS);
  const archive::MemorySource source(file);
  archive::BomStoreReader store(source);
  std::string error;
  REQUIRE(store.open(16, error));
  const auto check = [&](const std::string &tree, size_t entry, size_t position,
                         uint8_t value, const std::string &expected) {
    archive::BomTree content;
    CHECK(store.readTree(store.findVariable(tree), 4096, content, error));
    REQUIRE(entry < content.entries.size());
    util::Bytes changed = file;
    uint8_t &byte =
        changed[getOffset(file, content.entries[entry].value) + position];
    CHECK(byte != value);
    byte = value;
    CHECK_EQ(read(changed), expected);
  };
  check("APPEARANCEKEYS", 1, 0, 2, "APPEARANCEKEYS has an unknown appearance");
  check("FACETKEYS", 0, 0, 1, "invalid facet AppIcon");
  check("FACETKEYS", 0, 4, 2, "invalid facet AppIcon");
  check("FACETKEYS", 0, 12, 181, "invalid facet AppIcon");
  check("FACETKEYS", 0, 16, 0, "invalid facet AppIcon");
  check("BITMAPKEYS", 0, 12, 1, "the masks of AppIcon are invalid");
  check("BITMAPKEYS", 0, 16 + 8, 7,
        "the masks of AppIcon do not match the renditions");
}

TEST("pixels in chunks and with another compression are not decoded") {
  // The pixels look like a chunk of two rows.
  util::Bytes pixels = util::toBytes("KCBC");
  pixels.resize(24);
  pixels[12] = 2;
  pixels[16] = 4;
  size_t rendition = 0;
  const util::Bytes file = makeRaw(3, 2, pixels, rendition);
  const size_t envelope =
      rendition + 184 + util::readLE32(&file[rendition + 168]);
  std::string listing;

  util::Bytes changed = file;
  changed[envelope + 8] = 4;
  CHECK_EQ(read(changed, &listing), "");
  CHECK_CONTAINS(listing, " undecoded=1\n");

  changed[envelope + 4] = 1;
  changed[envelope + 12] = 1;
  CHECK_EQ(read(changed, &listing), "");
  CHECK_CONTAINS(listing, " undecoded=1\n");
  CHECK_EQ(harness::checkCar(changed).listing, listing);

  const std::string error =
      "rendition a.png: the lengths of the pixels do not match";
  for (const auto &change : std::vector<std::pair<size_t, uint8_t>>{
           {12, 2}, {12, 0}, {16, 'X'}, {20, 1}, {28, 1}, {28, 0}, {32, 5}}) {
    util::Bytes damaged = changed;
    damaged[envelope + change.first] = change.second;
    CHECK_EQ(read(damaged), error);
  }
}

TEST("rows with padding are read without it") {
  // Two rows of 12 bytes become two of 8 with 4 bytes of padding.
  util::Bytes pixels(24);
  for (size_t i = 0; i < pixels.size(); ++i)
    pixels[i] = static_cast<uint8_t>(i);
  size_t rendition = 0;
  util::Bytes file = makeRaw(3, 2, pixels, rendition);
  file[rendition + 12] = 2;
  const archive::MemorySource source(file);
  CarReader reader(source);
  std::string error;
  REQUIRE(reader.open(error));
  util::Bytes data;
  bool decoded = false;
  CHECK(reader.readData(reader.getRenditions()[0], data, decoded, error));
  CHECK(decoded);
  CHECK(data ==
        (util::Bytes{0, 1, 2, 3, 4, 5, 6, 7, 12, 13, 14, 15, 16, 17, 18, 19}));
}

TEST("a damaged catalog does not crash the reader") {
  std::mt19937 random(1);
  for (CarProfile profile : {CAR_MACOS, CAR_IOS}) {
    const util::Bytes file = harness::makeCarSample(profile);
    for (int i = 0; i < 2000; ++i)
      read(harness::mutateBytes(file, random));
  }
}
