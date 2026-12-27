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

#include <algorithm>
#include <functional>
#include <random>
#include <string>
#include <utility>
#include <vector>

#include "common/base/util/bytes.h"
#include "common/formats/archive/bom-store.h"
#include "common/formats/archive/source.h"
#include "common/formats/compress/gzip.h"
#include "common/formats/compress/sink.h"
#include "common/formats/image/car-names.h"
#include "common/tests/harness/car-check.h"
#include "common/tests/harness/car-edit.h"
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
  check(start + 12, 0, where + "wrong value of a TLV");
  check(start + 20, 200, where + "invalid header of a bitmap");
  check(start + 24, 'X', where + "wrong pixel format");
  check(start + 36, 13, where + "unknown layout 13");
  check(start + 36, 9, where + "wrong pixel format");
  check(start + 167, 1, "invalid header of a rendition");
  check(start + 168, 1, where + "the lengths do not match");
  check(start + 184, 3, where + "wrong TLVs of a bitmap");
  check(start + 188, 255, where + "invalid TLVs");
  check(start + 192, 2, where + "wrong value of a TLV");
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
  check(record + 56, 0, invalid);
  const CarRendition &sizes = find(reader, 1010, "AppIcon");
  const size_t list = getOffset(file, sizes.block) + sizes.offset;
  check(list + 8, 1, "rendition AppIcon: invalid icon sizes");
  check(list + 20, 2, "rendition AppIcon: invalid icon sizes");
  check(list + 20, 3, "the icon image16.png has none of the icon sizes");
  check(list + 12, 17, "the icon image16.png has none of the icon sizes");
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
  CHECK_CONTAINS(listing, " stored=");
  CHECK_EQ(harness::checkCar(changed).listing, listing);
  {
    const archive::MemorySource source(changed);
    CarReader reader(source);
    std::string error;
    REQUIRE(reader.open(error));
    util::Bytes data;
    bool decoded = true;
    CHECK(reader.readData(reader.getRenditions()[0], data, decoded, error));
    CHECK(!decoded);
    CHECK(data == util::Bytes(changed.begin() + envelope,
                              changed.begin() + envelope + 16 + 24));
  }
  // Damage is not found, but it changes the listing.
  std::string other;
  util::Bytes damagedPixels = changed;
  damagedPixels[envelope + 39] = 1;
  CHECK_EQ(read(damagedPixels, &other), "");
  CHECK(other != listing);
  CHECK_EQ(harness::checkCar(damagedPixels).listing, other);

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
  harness::CarEditor editor(makeRaw(3, 2, pixels, rendition));
  harness::CarRenditionRecord record(editor.renditions[0].value);
  record.setSize(2, 2);
  editor.renditions[0].value = record.join();
  const util::Bytes file = editor.write();
  CHECK_EQ(harness::checkCar(file).error, "");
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

namespace {

// The errors of the reader and of the script, which are empty for a valid file.
void checkBoth(const util::Bytes &file, const std::string &error,
               const std::string &scriptError) {
  CHECK_EQ(read(file), error);
  CHECK_EQ(harness::checkCar(file).error, scriptError);
}

void change(harness::CarRecord &record,
            const std::function<void(harness::CarRenditionRecord &)> &edit) {
  harness::CarRenditionRecord rendition(record.value);
  edit(rendition);
  record.value = rendition.join();
}

void appendNumbers(util::Bytes &bytes, const std::vector<uint32_t> &numbers) {
  for (uint32_t number : numbers) {
    bytes.resize(bytes.size() + 4);
    util::writeLE32(&bytes[bytes.size() - 4], number);
  }
}

} // unnamed namespace

TEST("a catalog that was taken apart is still valid") {
  for (CarProfile profile : {CAR_MACOS, CAR_IOS})
    checkBoth(harness::CarEditor(harness::makeCarSample(profile)).write(), "",
              "");
}

TEST("the trees of a catalog repeat keys of the same length") {
  harness::CarEditor editor(harness::makeCarSample(CAR_IOS));
  // The names of the facets have different lengths.
  for (const std::string tree : {"FACETKEYS", "RENDITIONS"})
    checkBoth(editor.write(tree),
              tree + ": the keys are not repeated in the nodes",
              tree + ": head");

  // A head that says that the lengths differ, for a leaf without copies.
  const util::Bytes file = editor.write("RENDITIONS");
  const archive::MemorySource source(file);
  archive::BomStoreReader store(source);
  std::string error;
  REQUIRE(store.open(16, error));
  archive::BomStoreWriter writer({16, 256, 8});
  for (uint32_t i = 1; i <= store.getBlockCount(); ++i) {
    util::Bytes data;
    REQUIRE(store.readBlock(i, data, error));
    if (i == store.findVariable("RENDITIONS")) {
      data.resize(25, 0xff);
      data.resize(29);
    }
    writer.add(data);
  }
  for (const auto &variable : store.getVariables())
    REQUIRE(writer.addVariable(variable.first, variable.second, error));
  compress::MemorySink sink;
  REQUIRE(writer.write(sink, error));
  checkBoth(sink.bytes, "RENDITIONS: the keys are not repeated in the nodes",
            "RENDITIONS: key length");
}

TEST("the pixels of a catalog are one gzip member of their size") {
  const std::string name = "image8.png";
  const util::Bytes file = harness::makeCarSample(CAR_IOS);
  const auto check = [&](const std::function<void(util::Bytes &)> &edit,
                         const std::string &error,
                         const std::string &scriptError) {
    harness::CarEditor editor(file);
    change(editor.find(name, 181), [&](harness::CarRenditionRecord &record) {
      util::Bytes stream(record.payload.begin() + 16, record.payload.end());
      edit(stream);
      record.payload.resize(12);
      appendNumbers(record.payload, {static_cast<uint32_t>(stream.size())});
      util::append(record.payload, stream);
    });
    checkBoth(editor.write(), "rendition image8.png: gzip: " + error,
              "rendition 'image8.png' (layout 12): gzip: " + scriptError);
  };
  const std::string after = "data after the gzip member";
  // The size of the pixels, as at the end of the member.
  check([](util::Bytes &stream) { appendNumbers(stream, {8 * 8 * 4}); }, after,
        "data after the stream");
  // The script wants the header of actool.
  const auto encode = [](const util::Bytes &data) {
    util::Bytes member;
    std::string error;
    REQUIRE(
        compress::encodeGzipBlock(6, data.data(), data.size(), member, error));
    member[8] = 0;
    member[9] = 3;
    return member;
  };
  const util::Bytes empty = encode({}), bomb = encode(util::Bytes(20000000));
  check(
      [&](util::Bytes &stream) {
        stream.insert(stream.begin(), empty.begin(), empty.end());
      },
      after, "data after the stream");
  CHECK(bomb.size() < 100000);
  harness::CarEditor editor(file);
  change(editor.find(name, 181), [&](harness::CarRenditionRecord &record) {
    record.payload.resize(12);
    appendNumbers(record.payload, {static_cast<uint32_t>(bomb.size())});
    util::append(record.payload, bomb);
  });
  const util::Bytes changed = editor.write();
  CHECK_CONTAINS(read(changed), "rendition image8.png: gzip: ");
  CHECK_EQ(harness::checkCar(changed).error,
           "rendition 'image8.png' (layout 12): gzip: more than the pixels");
}

TEST("a bitmap that is too large is refused even if it is not decoded") {
  const auto check = [](uint32_t width, uint32_t height, bool valid) {
    harness::CarEditor editor(harness::makeCarSample(CAR_IOS));
    change(editor.find("image8.png", 181),
           [&](harness::CarRenditionRecord &record) {
             record.setSize(width, height);
             record.payload[8] = 4;
           });
    checkBoth(editor.write(),
              valid ? "" : "rendition image8.png: the bitmap is too large",
              valid ? "" : "rendition 'image8.png' (layout 12): too large");
  };
  check(32768, 1, true);
  check(32769, 1, false);
  check(1, 32769, false);
  check(8000, 8000, true);
  check(8001, 8000, false);
}

TEST("every icon has a size and every size has an icon") {
  const util::Bytes file = harness::makeCarSample(CAR_IOS);
  const auto check = [&](const std::function<void(harness::CarEditor &)> &edit,
                         const std::string &error,
                         const std::string &scriptError) {
    harness::CarEditor editor(file);
    edit(editor);
    checkBoth(editor.write(), error, scriptError);
  };
  const auto addIcon = [](harness::CarEditor &editor, uint16_t appearance,
                          uint16_t index, uint32_t size) {
    harness::CarRecord icon = editor.find("image32.png", 220);
    editor.set(icon, CAR_APPEARANCE, appearance);
    editor.set(icon, CAR_DIMENSION2, index);
    change(icon, [&](harness::CarRenditionRecord &record) {
      record.setSize(size, size);
      record.payload[8] = 4; // not decoded
    });
    editor.renditions.push_back(icon);
  };
  const std::string noSize = "the icon image32.png has none of the icon sizes";
  // The icons of an appearance share the sizes.
  check([&](harness::CarEditor &editor) { addIcon(editor, 1, 2, 32); }, "", "");
  check([&](harness::CarEditor &editor) { addIcon(editor, 0, 3, 32); }, noSize,
        "icon 'image32.png': there is no size 3");
  check([&](harness::CarEditor &editor) { addIcon(editor, 1, 3, 32); }, noSize,
        "icon 'image32.png': there is no size 3");
  check([&](harness::CarEditor &editor) { addIcon(editor, 1, 2, 31); }, noSize,
        "sizes 'AppIcon': image 2 has 31x31 pixels");
  check(
      [&](harness::CarEditor &editor) {
        editor.set(editor.find("image32.png", 220), CAR_APPEARANCE, 1);
      },
      "", "");
  check(
      [&](harness::CarEditor &editor) {
        editor.set(editor.find("AppIcon", 218), CAR_APPEARANCE, 1);
      },
      "the icon sizes of AppIcon have an appearance",
      "sizes 'AppIcon': appearance");
}

TEST("only an atlas has no identifier") {
  const util::Bytes file = harness::makeCarSample(CAR_IOS);
  {
    harness::CarEditor editor(file);
    harness::CarRecord color = editor.find("Folder/Gr\u00fcn", 217);
    editor.set(color, CAR_IDENTIFIER, 0);
    editor.renditions.push_back(color);
    checkBoth(editor.write(), "rendition Folder/Gr\u00fcn: no identifier",
              "rendition 'Folder/Gr\u00fcn' has the identifier 0");
  }
  {
    harness::CarEditor editor(file);
    harness::CarRecord atlas = editor.find("image8.png", 181);
    editor.set(atlas, CAR_IDENTIFIER, 0);
    editor.set(atlas, CAR_ELEMENT, 9);
    change(atlas, [](harness::CarRenditionRecord &record) {
      util::writeLE16(&record.header[36], 1004);
      record.tlvs.erase(record.tlvs.begin() + 1);
      std::fill(record.tlv(1001).begin() + 4, record.tlv(1001).end(),
                uint8_t(0));
    });
    editor.renditions.push_back(atlas);
    checkBoth(editor.write(), "", "");
  }
}

// The reader accepts every number that is not 0 and unique, as actool gives
// other ones than the hashes. The script keeps the rule of our files.
TEST("the identifiers of our files are the hashes of the names") {
  {
    harness::CarEditor editor(harness::makeCarSample(CAR_IOS));
    const uint16_t data = hashCarName("Data"), image = hashCarName("Image");
    editor.swapIdentifiers(data, image);
    const util::Bytes file = editor.write();
    CHECK_EQ(read(file), "");
    CHECK_CONTAINS(harness::checkCar(file).error, " has the identifier ");
  }

  // Two names with one hash: the first one has it.
  CarWriter writer({CAR_IOS, "12.0", "test", ""});
  std::string error;
  for (const char *name : {"n30207", "n162390"})
    CHECK(writer.addColor(name, {}, {CAR_SRGB, {0, 0, 0, 1}, ""}, error));
  compress::MemorySink sink;
  REQUIRE(writer.write(sink, error));
  harness::CarEditor editor(sink.bytes);
  checkBoth(editor.write(), "", "");
  editor.swapIdentifiers(1000, 1001);
  checkBoth(editor.write(), "",
            "facet 'n162390' has the identifier 1001 instead of 1000");
}

TEST("the names of facets are decomposed") {
  harness::CarEditor editor(harness::makeCarSample(CAR_IOS));
  for (harness::CarRecord &facet : editor.facets)
    if (util::toString(facet.key) == "Folder/Gru\u0308n")
      facet.key = util::toBytes("Folder/Gr\u00fcn");
  const util::Bytes file = editor.write();
  CHECK_EQ(read(file),
           "the name of a facet is not decomposed: Folder/Gr\u00fcn");
  CHECK_CONTAINS(harness::checkCar(file).error, " is not decomposed");
}

TEST("the TLVs of a rendition have the values of actool") {
  const util::Bytes file = harness::makeCarSample(CAR_IOS);
  const auto check = [&](const std::string &name, uint16_t part, uint32_t tag,
                         const std::function<void(util::Bytes &)> &edit,
                         const std::string &scriptError) {
    harness::CarEditor editor(file);
    change(editor.find(name, part),
           [&](harness::CarRenditionRecord &record) { edit(record.tlv(tag)); });
    const util::Bytes changed = editor.write();
    CHECK_EQ(read(changed), "rendition " + name + ": wrong value of a TLV");
    CHECK_CONTAINS(harness::checkCar(changed).error, "): " + scriptError);
  };
  const auto add = [](util::Bytes &value) { value.push_back(0); };
  const auto shorten = [](util::Bytes &value) { value.pop_back(); };
  const struct {
    uint32_t tag;
    const char *error;
    std::vector<size_t> positions; // that have one valid value
  } tags[] = {{1001, "TLV of the slices", {}},
              {1003, "TLV of the metrics", {0, 4, 8, 12, 16, 20, 24}},
              {1004, "TLV of the opacity", {0, 3, 4, 7}},
              {1006, "TLV of the orientation", {0, 3}},
              {1007, "TLV of the bytes of a row", {}}};
  for (const auto &tag : tags) {
    check("image8.png", 181, tag.tag, add, tag.error);
    check("image8.png", 181, tag.tag, shorten, tag.error);
    for (size_t position : tag.positions)
      check(
          "image8.png", 181, tag.tag,
          [&](util::Bytes &value) { value[position] ^= 2; }, tag.error);
  }
  const auto setByte = [](util::Bytes &value) { value[7] = 0x3f; };
  check("Folder/Gr\u00fcn", 217, 1004, setByte, "TLV of the opacity");
  check("AppIcon", 218, 1004, setByte, "TLV of the opacity");
  check(
      "CoreStructuredImage", 181, 1004,
      [](util::Bytes &value) { value[7] = 0; }, "TLV of the opacity");

  // The number of slices belongs to the layout.
  harness::CarEditor editor(file);
  change(editor.find("image8.png", 181),
         [](harness::CarRenditionRecord &record) {
           record.tlv(1001)[0] = 2;
           record.tlv(1001).resize(4 + 2 * 16);
         });
  checkBoth(editor.write(), "rendition image8.png: wrong number of slices",
            "rendition 'image8.png' (layout 12): number of slices");
}

TEST("an alpha of actool outside of 0 to 1 is read") {
  util::Bytes file = harness::makeCarSample(CAR_IOS);
  const archive::MemorySource source(file);
  CarReader reader(source);
  std::string error;
  REQUIRE(reader.open(error));
  const CarRendition &color = find(reader, 1009, "Folder/Gr\xc3\xbcn");
  // The last byte of the last component: 1.0 becomes -1.0.
  file[getOffset(file, color.block) + color.offset + 47] = 0xbf;
  checkBoth(file, "",
            "rendition 'Folder/Gr\u00fcn' (layout 1009): components of the "
            "color");
}

TEST("the type of data and the name of a system color are ASCII") {
  const util::Bytes file = harness::makeCarSample(CAR_IOS);
  for (const char *text : {"\u00fc", "\xff\xff", "\0a"}) {
    harness::CarEditor editor(file);
    change(editor.find("Folder/Gr\u00fcn", 217),
           [&](harness::CarRenditionRecord &record) {
             std::copy(text, text + 2, record.payload.end() - 2);
           });
    checkBoth(editor.write(), "rendition Folder/Gr\u00fcn: invalid color",
              "rendition 'Folder/Gr\u00fcn' (layout 1009): name of a system "
              "color");
  }
  for (const char *text : {"\u00fc", "\xff\xff"}) {
    harness::CarEditor editor(file);
    change(editor.find("CoreStructuredImage", 181),
           [&](harness::CarRenditionRecord &record) {
             std::copy(text, text + 2, record.tlv(1005).end() - 3);
           });
    checkBoth(editor.write(), "rendition CoreStructuredImage: invalid data",
              "rendition 'CoreStructuredImage' (layout 1000): type of a data "
              "set");
  }
}

TEST("a damaged catalog does not crash the reader") {
  std::mt19937 random(1);
  for (CarProfile profile : {CAR_MACOS, CAR_IOS}) {
    const util::Bytes file = harness::makeCarSample(profile);
    for (int i = 0; i < 2000; ++i)
      read(harness::mutateBytes(file, random));
  }
}

TEST("a file over the limit of a reader is refused") {
  struct Large : archive::Source {
    uint64_t size() const override { return image::MaxCarFileSize + 1; }
    bool read(uint64_t, uint8_t *, size_t, std::string &) const override {
      FAIL("the reader read from the file");
      return false;
    }
  } source;
  image::CarReader reader(source);
  std::string error;
  CHECK(!reader.open(error));
  CHECK_EQ(error, "the file is over 1073741824 bytes");
}
