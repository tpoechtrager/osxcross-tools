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

// The files are checked by scripts/car-check.py, which shares nothing with the
// writer. Its rules come from files of actool of Xcode 27.3.

#include "common/formats/image/car.h"

#include <algorithm>
#include <functional>
#include <limits>
#include <string>
#include <vector>

#include "common/base/util/bytes.h"
#include "common/crypto/crypto.h"
#include "common/formats/archive/bom-store.h"
#include "common/formats/archive/source.h"
#include "common/formats/compress/sink.h"
#include "common/formats/image/car-reader.h"
#include "common/tests/harness/car-check.h"
#include "test-framework/test.h"

using namespace image;

namespace {

CarOptions makeOptions(CarProfile profile) {
  CarOptions options;
  options.profile = profile;
  options.deploymentTarget = "11.0";
  options.producer = "test 1.0";
  return options;
}

CarColor makeColor(double red) {
  CarColor color;
  color.space = CAR_SRGB;
  color.components = {red, 0.5, 0.25, 1};
  return color;
}

// A gradient, which is opaque or has an alpha that changes with the column.
CarBitmap makeBitmap(uint32_t width, uint32_t height, bool opaque = true,
                     CarPixelFormat format = CAR_BGRA8) {
  CarBitmap bitmap;
  bitmap.fileName = "image.png";
  bitmap.width = width;
  bitmap.height = height;
  bitmap.format = format;
  bitmap.intent = CAR_AUTOMATIC;
  bitmap.compression = CAR_GZIP;
  const size_t size = getCarPixelSize(format);
  const bool half = format == CAR_RGBA_HALF || format == CAR_GRAY_ALPHA_HALF;
  for (uint32_t y = 0; y < height; ++y)
    for (uint32_t x = 0; x < width; ++x) {
      const uint8_t alpha =
          opaque ? 255 : static_cast<uint8_t>(x * 200 / width);
      util::Bytes pixel(size, static_cast<uint8_t>(alpha * (y % 7) / 7));
      if (half) {
        pixel[size - 2] = 0;
        pixel[size - 1] = opaque ? 0x3c : 0x38;
      } else {
        pixel[size - 1] = alpha;
      }
      util::append(bitmap.pixels, pixel);
    }
  return bitmap;
}

CarBitmap makeIcon(uint32_t size) {
  CarBitmap bitmap = makeBitmap(size, size, false);
  bitmap.intent = CAR_ORIGINAL;
  bitmap.fileName = "icon" + std::to_string(size) + ".png";
  return bitmap;
}

std::string digest(const util::Bytes &bytes) {
  return util::toHex(crypto::hash(crypto::SHA256, bytes)).substr(0, 16);
}

// Calls of a writer that must not fail.
class Catalog {
public:
  explicit Catalog(CarProfile profile) : writer(makeOptions(profile)) {}

  void color(const std::string &name, const CarKey &key, double red) {
    require(writer.addColor(name, key, makeColor(red), error));
  }
  void bitmap(const std::string &name, const CarKey &key,
              const CarBitmap &image) {
    require(writer.addBitmap(name, key, image, error));
  }
  void icon(const std::string &name, const CarKey &key, uint32_t size) {
    require(writer.addIcon(name, key, makeIcon(size), error));
  }
  void sizes(const std::string &name, const CarKey &key,
             const std::vector<CarIconSize> &list) {
    require(writer.addIconSizes(name, key, list, error));
  }
  void data(const std::string &name, const std::string &text) {
    const CarData content = {util::toBytes(text), "public.json"};
    require(writer.addData(name, {}, content, error));
  }
  util::Bytes write() {
    compress::MemorySink sink;
    require(writer.write(sink, error));
    return sink.bytes;
  }
  std::string refusal() {
    compress::MemorySink sink;
    CHECK(!writer.write(sink, error));
    CHECK(sink.bytes.empty());
    return error;
  }

  CarWriter writer;

private:
  void require(bool success) {
    if (!success)
      FAIL("the writer failed: " + error);
  }

  std::string error;
};

// The listing of a valid file.
std::string list(const util::Bytes &file) {
  const harness::CarCheck check = harness::checkCar(file);
  if (!check.error.empty())
    FAIL("the file is not valid: " + check.error);
  return check.listing;
}

} // unnamed namespace

TEST("a catalog for macOS") {
  Catalog catalog(CAR_MACOS);
  const CarBitmap one = makeBitmap(40, 30);
  CarBitmap two = makeBitmap(80, 60, false);
  two.intent = CAR_TEMPLATE;
  catalog.bitmap("Picture", {{CAR_SCALE, 1}}, one);
  catalog.bitmap("Picture", {{CAR_SCALE, 2}}, two);
  catalog.color("Tint", {}, 1);
  catalog.color("Tint", {{CAR_APPEARANCE, 1}}, 0);
  catalog.data("Data", "{}");
  const std::string masks = " masks=ffffffff,1,ffffffff,ffffffff,1,ffffffff,1,";
  const std::string listing = list(catalog.write());
  CHECK_EQ(listing.substr(0, listing.find("rendition ")),
           "platform=macosx deployment=11.0 renditions=5 undecoded=0\n"
           "format appearance localization element part size identifier layer "
           "scale\n"
           "appearance 0 NSAppearanceNameSystem\n"
           "appearance 1 NSAppearanceNameDarkAqua\n"
           "facet 31139 part=181" +
               masks +
               "2 'Data'\n"
               "facet 63897 part=181" +
               masks +
               "6 'Picture'\n"
               "facet 35121 part=217" +
               masks + "2 'Tint'\n");
  CHECK_CONTAINS(listing, "rendition element=85 part=181 identifier=31139 "
                          "scale=1 layout=1000 flags=0x0 0x0@100 DATA space=0 "
                          "data=" +
                              digest(util::toBytes("{}")) +
                              " name='CoreStructuredImage' public.json\n");
  CHECK_CONTAINS(listing, "rendition element=85 part=181 identifier=63897 "
                          "scale=1 layout=12 flags=0x10 40x30@100 ARGB "
                          "space=1 data=" +
                              digest(one.pixels) + " name='image.png'\n");
  CHECK_CONTAINS(listing, "rendition element=85 part=181 identifier=63897 "
                          "scale=2 layout=12 flags=0x8 80x60@200 ARGB "
                          "space=1 data=" +
                              digest(two.pixels) + " name='image.png'\n");
  CHECK_CONTAINS(listing, "rendition appearance=1 element=85 part=217 "
                          "identifier=35121 scale=1 layout=1009 flags=0x0 "
                          "0x0@0 - space=0 ");
}

TEST("a catalog for iOS with every attribute") {
  Catalog catalog(CAR_IOS);
  const CarBitmap image = makeBitmap(12, 12);
  catalog.bitmap("A", {{CAR_SCALE, 3}}, image);
  catalog.bitmap("A", {{CAR_SCALE, 2}, {CAR_IDIOM, 1}, {CAR_DIRECTION, 4}},
                 image);
  catalog.bitmap("A", {{CAR_SCALE, 2}, {CAR_IDIOM, 2}, {CAR_DIRECTION, 5}},
                 image);
  catalog.bitmap("A",
                 {{CAR_SCALE, 2}, {CAR_WIDTH_CLASS, 2}, {CAR_HEIGHT_CLASS, 1}},
                 image);
  const CarBitmap wide = makeBitmap(12, 12, true, CAR_RGBA_HALF);
  catalog.bitmap("A", {{CAR_SCALE, 2}, {CAR_GAMUT, 1}}, wide);
  catalog.bitmap("A", {{CAR_SCALE, 2}, {CAR_IDIOM, 4}, {CAR_APPEARANCE, 3}},
                 image);
  catalog.color("B", {}, 1);
  const std::string listing = list(catalog.write());
  CHECK_CONTAINS(
      listing,
      "platform=ios deployment=11.0 renditions=7 undecoded=0\n"
      "format appearance localization scale idiom subtype gamut direction "
      "class-h class-v identifier element part\n"
      "appearance 0 UIAppearanceAny\n"
      "appearance 3 UIAppearanceHighContrastDark\n"
      "facet 5802 part=181 masks=ffffffff,1,c,17,1,3,31,5,3,ffffffff,"
      "ffffffff,ffffffff 'A'\n");
  CHECK_CONTAINS(listing, "rendition scale=2 gamut=1 identifier=5802 "
                          "element=85 part=181 layout=12 flags=0x10 "
                          "12x12@200 RGBW space=4 data=" +
                              digest(wide.pixels) + " ");
}

TEST("the icon of an app for iOS") {
  Catalog catalog(CAR_IOS);
  const CarKey large = {{CAR_IDIOM, 1}, {CAR_SUBTYPE, 1792}};
  catalog.sizes("AppIcon", {{CAR_IDIOM, 1}}, {{20, 20, 1}, {83, 83, 2}});
  catalog.sizes("AppIcon", large, {{90, 90, 3}});
  catalog.icon("AppIcon", {{CAR_IDIOM, 1}, {CAR_SCALE, 2}, {CAR_DIMENSION2, 1}},
               40);
  catalog.icon("AppIcon", {{CAR_IDIOM, 1}, {CAR_SCALE, 3}, {CAR_DIMENSION2, 1}},
               60);
  // 83.5 points.
  const CarKey pad = {{CAR_IDIOM, 1}, {CAR_SCALE, 2}, {CAR_DIMENSION2, 2}};
  catalog.icon("AppIcon", pad, 167);
  CarKey dark = pad;
  dark[CAR_APPEARANCE] = 1;
  catalog.icon("AppIcon", dark, 167);
  CarKey largeIcon = large;
  largeIcon[CAR_SCALE] = 2;
  largeIcon[CAR_DIMENSION2] = 3;
  catalog.icon("AppIcon", largeIcon, 180);
  CHECK_CONTAINS(
      list(catalog.write()),
      "platform=ios deployment=11.0 renditions=7 undecoded=0\n"
      "format appearance localization scale idiom subtype dim2 identifier "
      "element part\n"
      "appearance 0 UIAppearanceAny\n"
      "appearance 1 UIAppearanceDark\n"
      "facet 6849 part=220 masks=ffffffff,1,e,2,10001,f,ffffffff,ffffffff,"
      "ffffffff 'AppIcon'\n");
}

TEST("a catalog for Mac Catalyst has the keys of iOS") {
  Catalog catalog(CAR_CATALYST);
  catalog.bitmap("A", {{CAR_SCALE, 2}, {CAR_IDIOM, 2}}, makeBitmap(4, 4));
  CHECK_CONTAINS(list(catalog.write()),
                 "platform=macosx-ios deployment=11.0 renditions=1 "
                 "undecoded=0\n"
                 "format appearance localization scale idiom subtype "
                 "identifier element part\n"
                 "appearance 0 UIAppearanceAny\n"
                 "facet 5802 part=181 masks=ffffffff,1,4,4,1,ffffffff,"
                 "ffffffff,ffffffff 'A'\n");
}

TEST("every pixel format and compression of a bitmap") {
  for (CarPixelFormat format :
       {CAR_BGRA8, CAR_GRAY_ALPHA8, CAR_RGBA_HALF, CAR_GRAY_ALPHA_HALF})
    for (CarCompression compression : {CAR_UNCOMPRESSED, CAR_GZIP})
      for (bool opaque : {true, false}) {
        Catalog catalog(CAR_MACOS);
        CarBitmap image = makeBitmap(33, 21, opaque, format);
        image.compression = compression;
        catalog.bitmap("A", {{CAR_SCALE, 1}}, image);
        const util::Bytes file = catalog.write();
        CHECK_CONTAINS(list(file), " data=" + digest(image.pixels) + " ");
        const uint8_t tag[] = {'M', 'L', 'E', 'C'};
        const auto envelope =
            std::search(file.begin(), file.end(), tag, tag + 4);
        REQUIRE(envelope != file.end());
        CHECK_EQ(util::readLE32(&envelope[4]), opaque ? 2u : 0u);
        CHECK_EQ(util::readLE32(&envelope[8]),
                 static_cast<uint32_t>(compression));
      }

  // gzip would be larger.
  Catalog catalog(CAR_MACOS);
  const CarBitmap pixel = makeBitmap(1, 1);
  catalog.bitmap("A", {{CAR_SCALE, 1}}, pixel);
  CHECK_CONTAINS(list(catalog.write()), "data=" + digest(pixel.pixels));
}

TEST("colors of every color space") {
  Catalog catalog(CAR_IOS);
  std::string error;
  for (int space = CAR_SRGB; space <= CAR_EXTENDED_GRAY; ++space) {
    CarColor color = makeColor(-0.5);
    color.space = static_cast<CarColorSpace>(space);
    if (space == CAR_GRAY || space == CAR_EXTENDED_GRAY)
      color.components = {0.5, 0};
    CHECK(catalog.writer.addColor("color" + std::to_string(space), {}, color,
                                  error));
  }
  CarColor color = makeColor(1);
  color.systemName = "labelColor";
  CHECK(catalog.writer.addColor("system", {}, color, error));
  CHECK_CONTAINS(list(catalog.write()), "renditions=7");
}

TEST("asset names in a catalog are decomposed and those of colors are not") {
  Catalog catalog(CAR_MACOS);
  catalog.color("Folder/Gru\u0308n", {}, 1);
  const std::string listing = list(catalog.write());
  CHECK_CONTAINS(listing, " 'Folder/Gru\\u0308n'\n");
  CHECK_CONTAINS(listing, " name='Folder/Gr\\xfcn'\n");
}

TEST("a catalog with more entries than a node of its trees holds") {
  // More than 126 identifiers need a branch, more than 510 renditions, too.
  // Names of the same length have repeated keys.
  for (int count : {126, 127, 510, 511, 8100}) {
    Catalog catalog(CAR_MACOS);
    for (int i = 0; i < count; ++i)
      catalog.color("color" + std::to_string(10000 + i), {}, 1);
    CHECK_CONTAINS(list(catalog.write()),
                   "renditions=" + std::to_string(count) + " ");
  }
}

TEST("the bytes of a catalog do not depend on the order of the calls") {
  std::vector<std::function<void(Catalog &)>> calls = {
      [](Catalog &c) { c.color("n30207", {}, 1); },
      [](Catalog &c) { c.color("n95176", {}, 0); },
      [](Catalog &c) { c.data("n162390", "{}"); },
      [](Catalog &c) { c.bitmap("A", {{CAR_SCALE, 1}}, makeBitmap(4, 4)); },
      // A value of 0 is the same as none.
      [](Catalog &c) {
        c.bitmap("A", {{CAR_SCALE, 2}, {CAR_IDIOM, 0}}, makeBitmap(8, 8));
      }};
  Catalog first(CAR_IOS), second(CAR_IOS);
  for (const auto &call : calls)
    call(first);
  std::reverse(calls.begin(), calls.end());
  for (const auto &call : calls)
    call(second);
  const util::Bytes file = first.write();
  CHECK(file == second.write());
  // The three names with the same hash have other identifiers.
  CHECK_CONTAINS(list(file), "facet 1000 part=181 ");
}

TEST("colors for locales and the tree that names them") {
  Catalog catalog(CAR_IOS);
  uint16_t german = 0, unused = 0;
  std::string error;
  REQUIRE(catalog.writer.addLocalization("de", german, error));
  REQUIRE(catalog.writer.addLocalization("fr", unused, error));
  CHECK_EQ(german, 4651);
  CHECK(!catalog.writer.addLocalization("", unused, error));
  REQUIRE(catalog.writer.addLocalization("\u00e9", unused, error));
  CHECK(!catalog.writer.addLocalization("e\u0301", unused, error));
  CHECK_EQ(error, "the locale e\u0301 is written in two forms");
  CHECK(!catalog.writer.addColor("C", {{CAR_LOCALIZATION, 1}}, makeColor(1),
                                 error));
  catalog.color("C", {}, 1);
  catalog.color("C", {{CAR_LOCALIZATION, german}}, 0);
  const std::string listing = list(catalog.write());
  CHECK_CONTAINS(listing, "localization 4651 'de'\n");
  // Only the locales of renditions are in the file.
  CHECK(listing.find("'fr'") == std::string::npos);
  CHECK_CONTAINS(listing, "masks=ffffffff,3,");
  CHECK_CONTAINS(listing, " localization=4651 ");
}

TEST("attributes that were not measured are refused") {
  const CarBitmap image = makeBitmap(4, 4);
  const struct {
    CarProfile profile;
    CarKey key;
    std::string error;
  } cases[] = {
      {CAR_MACOS, {}, "the bitmap has no scale: image.png"},
      {CAR_MACOS, {{CAR_SCALE, 3}}, "value 3 of the attribute 12"},
      {CAR_IOS, {{CAR_SCALE, 4}}, "value 4 of the attribute 12"},
      {CAR_MACOS, {{CAR_IDIOM, 1}}, "value 1 of the attribute 15"},
      {CAR_IOS, {{CAR_IDIOM, 3}}, "value 3 of the attribute 15"},
      {CAR_IOS, {{CAR_IDIOM, 5}}, "value 5 of the attribute 15"},
      {CAR_MACOS, {{CAR_WIDTH_CLASS, 1}}, "value 1 of the attribute 20"},
      {CAR_IOS, {{CAR_HEIGHT_CLASS, 3}}, "value 3 of the attribute 21"},
      {CAR_IOS, {{CAR_SUBTYPE, 571}}, "value 571 of the attribute 16"},
      {CAR_MACOS, {{CAR_SUBTYPE, 1792}}, "value 1792 of the attribute 16"},
      {CAR_IOS, {{CAR_MEMORY, 4}}, "value 4 of the attribute 22"},
      {CAR_IOS, {{CAR_GRAPHICS, 3}}, "value 3 of the attribute 23"},
      {CAR_MACOS, {{CAR_MEMORY, 1}}, "value 1 of the attribute 22"},
      {CAR_MACOS, {{CAR_APPEARANCE, 2}}, "value 2 of the attribute 7"},
      {CAR_IOS, {{CAR_APPEARANCE, 6}}, "value 6 of the attribute 7"},
      {CAR_IOS, {{CAR_GAMUT, 2}}, "value 2 of the attribute 24"},
      {CAR_IOS, {{CAR_DIRECTION, 1}}, "value 1 of the attribute 4"},
      {CAR_IOS, {{CAR_DIMENSION2, 1}}, "value 1 of the attribute 9"},
      {CAR_IOS, {{CAR_LOCALIZATION, 1}}, "value 1 of the attribute 13"},
      {CAR_IOS, {{CAR_TARGET, 5}}, "value 5 of the attribute 25"},
      {CAR_IOS, {{CAR_IDENTIFIER, 1}}, "value 1 of the attribute 17"},
      {CAR_IOS, {{26, 1}}, "value 1 of the attribute 26"},
      {CAR_IOS, {{1000, 1}}, "value 1 of the attribute 1000"}};
  for (const auto &test : cases) {
    CarWriter writer(makeOptions(test.profile));
    std::string error;
    CHECK(!writer.addBitmap("A", test.key, image, error));
    const std::string prefix = test.key.empty() ? "" : "unsupported ";
    CHECK_EQ(error, prefix + test.error);
  }

  CarWriter writer(makeOptions(CAR_IOS));
  std::string error;
  CHECK(!writer.addColor("A", {{CAR_SCALE, 2}}, makeColor(1), error));
  CHECK_EQ(error, "unsupported value 2 of the attribute 12");
  CHECK(!writer.addIcon("A", {{CAR_SCALE, 1}, {CAR_DIMENSION2, 32}},
                        makeIcon(4), error));
  CHECK_EQ(error, "unsupported value 32 of the attribute 9");
}

TEST("colors, images and data take the classes of the platforms") {
  Catalog catalog(CAR_IOS);
  std::string error;
  uint16_t index = 0;
  for (uint16_t subtype :
       {568, 569, 570, 1792, 2436, 2688, 2732, 32401}) {
    const CarKey key = {{CAR_IDIOM, ++index < 5 ? 1 : 7},
                        {CAR_SUBTYPE, subtype},
                        {CAR_MEMORY, 3},
                        {CAR_GRAPHICS, 2},
                        {CAR_WIDTH_CLASS, 1},
                        {CAR_DIRECTION, 4}};
    CarKey scaled = key;
    scaled[CAR_SCALE] = 2;
    REQUIRE(catalog.writer.addColor("Color", key, makeColor(1), error));
    REQUIRE(catalog.writer.addData("Data", key, {{1}, "public.data"}, error));
    REQUIRE(catalog.writer.addBitmap("Image", scaled, makeBitmap(4, 4), error));
  }
  // The script checks the masks and the key format.
  CHECK_CONTAINS(list(catalog.write()), "facet ");
}

TEST("sliced, Display P3, JPEG and directed images") {
  Catalog catalog(CAR_MACOS);
  std::string error;
  // 4 by 3 parts around a center of 1 by 1.
  CarSlicing nine = {CAR_NINE_STRETCH, {}, 8, 6};
  for (uint32_t y : {4u, 3u, 0u})
    for (uint32_t x : {0u, 4u, 5u})
      nine.parts.push_back({x, y, x == 4 ? 1u : x ? 3u : 4u,
                            y == 3 ? 1u : y ? 2u : 3u});
  const CarSlicing three = {CAR_HORIZONTAL_TILE,
                            {{0, 0, 4, 6}, {4, 0, 1, 6}, {5, 0, 3, 6}},
                            8,
                            6};
  REQUIRE(catalog.writer.addBitmap("Nine", {{CAR_SCALE, 1}}, makeBitmap(8, 6),
                                   nine, error));
  REQUIRE(catalog.writer.addBitmap("Three", {{CAR_SCALE, 2}},
                                   makeBitmap(8, 6), three, error));
  catalog.bitmap("Wide", {{CAR_SCALE, 1}, {CAR_GAMUT, 1}},
                 makeBitmap(4, 4, true, CAR_BGRA8_P3));
  catalog.bitmap("Direction", {{CAR_SCALE, 1}, {CAR_DIRECTION, 4}},
                 makeBitmap(4, 4));
  // A color and an image of one name, as actool writes them.
  catalog.color("Wide", {}, 1);
  const CarJpeg jpeg = {"a.jpg", {0xff, 0xd8, 0xff, 0xd9}, 40, 30, 6,
                        CAR_AUTOMATIC};
  REQUIRE(catalog.writer.addJpeg("Jpeg", {{CAR_SCALE, 1}}, jpeg,
                                 CarSlicing(), error));
  REQUIRE(catalog.writer.addJpeg("Cut", {{CAR_SCALE, 1}}, jpeg, nine, error));

  const std::string text = list(catalog.write());
  CHECK_CONTAINS(text, "layout=31 ");
  CHECK_CONTAINS(text, "layout=20 ");
  CHECK_CONTAINS(text, "JPEG");
  CHECK_CONTAINS(text, "flags=0x50 ");

  CarSlicing outside = three;
  outside.parts[2].width = 4;
  CHECK(!catalog.writer.addBitmap("A", {{CAR_SCALE, 1}}, makeBitmap(8, 6),
                                  outside, error));
  CHECK_EQ(error, "invalid slices of image.png");
  CarSlicing count = three;
  count.parts.pop_back();
  CHECK(!catalog.writer.addJpeg("A", {{CAR_SCALE, 1}}, jpeg, count, error));
  CHECK_EQ(error, "invalid JPEG image: a.jpg");
}

TEST("invalid contents of a catalog are refused") {
  CarWriter writer(makeOptions(CAR_IOS));
  std::string error;
  const CarKey key = {{CAR_SCALE, 1}};
  const auto bitmap = [&](const std::function<void(CarBitmap &)> &change) {
    CarBitmap image = makeBitmap(4, 4);
    change(image);
    CHECK(!writer.addBitmap("A", key, image, error));
    return error;
  };
  CHECK_EQ(bitmap([](CarBitmap &image) { image.width = 0; }),
           "the bitmap is empty: image.png");
  CHECK_EQ(bitmap([](CarBitmap &image) { image.width = 32769; }),
           "the bitmap is too large: image.png");
  CHECK_EQ(bitmap([](CarBitmap &image) { image.width = image.height = 8001; }),
           "the bitmap is too large: image.png");
  CHECK_EQ(bitmap([](CarBitmap &image) {
             image.format = CAR_RGBA_HALF;
             image.width = image.height = 6000;
           }),
           "the bitmap is too large: image.png");
  CHECK_EQ(bitmap([](CarBitmap &image) { image.pixels.pop_back(); }),
           "wrong number of pixels: image.png");
  CHECK_EQ(bitmap([](CarBitmap &image) {
             image.compression = static_cast<CarCompression>(3);
           }),
           "unknown compression of a bitmap");
  CHECK_EQ(
      bitmap([](CarBitmap &image) { image.fileName.clear(); }),
      "the name of a bitmap is empty, longer than 127 bytes or not UTF-8: ");
  const std::string tooLong(128, 'x');
  CHECK_EQ(
      bitmap([&](CarBitmap &image) { image.fileName = tooLong; }),
      "the name of a bitmap is empty, longer than 127 bytes or not UTF-8: " +
          tooLong);
  CHECK_EQ(bitmap([](CarBitmap &image) { image.fileName = "a\xff"; }),
           "the name of a bitmap is empty, longer than 127 bytes or not UTF-8: "
           "a\xff");

  const auto color = [&](const std::function<void(CarColor &)> &change) {
    CarColor value = makeColor(1);
    change(value);
    CHECK(!writer.addColor("A", {}, value, error));
    CHECK_EQ(error, "invalid color: A");
  };
  color([](CarColor &value) { value.components.pop_back(); });
  color([](CarColor &value) { value.components.clear(); });
  color([](CarColor &value) { value.components[3] = 1.5; });
  color([](CarColor &value) { value.space = CAR_GRAY; });
  color([](CarColor &value) { value.space = static_cast<CarColorSpace>(7); });
  color([](CarColor &value) {
    value.components[0] = std::numeric_limits<double>::quiet_NaN();
  });
  color([](CarColor &value) { value.systemName = "a\xff"; });
  color([](CarColor &value) { value.systemName = "gr\u00fcn"; });
  color([](CarColor &value) { value.systemName = std::string("a\0", 2); });
  CHECK(!writer.addColor(tooLong, {}, makeColor(1), error));
  CHECK_EQ(error, "the name of a color is longer than 127 bytes: " + tooLong);
  CHECK(!writer.addColor("", {}, makeColor(1), error));
  CHECK_EQ(error, "the name of an asset is empty");

  for (const char *type : {"", "a\xff", "gr\u00fcn"}) {
    CHECK(!writer.addData("A", {}, {{}, type}, error));
    CHECK_EQ(error, "invalid type of the data A");
  }
  CHECK(!writer.addIconSizes("A", {}, {}, error));
  CHECK_EQ(error, "the icon has no sizes: A");
  CHECK(!writer.addIconSizes("A", {}, {{1, 1, 1}, {2, 2, 1}}, error));
  CHECK_EQ(error, "invalid size 1 of the icon A");
  CarBitmap templateIcon = makeIcon(4);
  templateIcon.intent = CAR_TEMPLATE;
  CHECK(!writer.addIcon("A", {{CAR_SCALE, 1}, {CAR_DIMENSION2, 1}},
                        templateIcon, error));
  CHECK_EQ(error, "an icon is not a template: icon4.png");

  // Nothing was added.
  compress::MemorySink sink;
  CHECK(!writer.write(sink, error));
  CHECK_EQ(error, "the catalog is empty");
}

TEST("a catalog whose renditions do not match is refused") {
  {
    Catalog catalog(CAR_IOS);
    catalog.color("A", {}, 1);
    catalog.color("A", {{CAR_APPEARANCE, 0}}, 0);
    CHECK_EQ(catalog.refusal(), "two renditions of A have the same key");
  }
  {
    Catalog catalog(CAR_IOS);
    catalog.color("Gru\u0308n", {}, 1);
    std::string error;
    CHECK(!catalog.writer.addData("Gr\u00fcn", {}, {{}, "public.data"}, error));
    CHECK_EQ(error, "two kinds of assets have the name Gr\u00fcn");
  }
  const CarKey one = {{CAR_SCALE, 1}, {CAR_DIMENSION2, 1}};
  {
    Catalog catalog(CAR_MACOS);
    catalog.icon("Icon", one, 16);
    CHECK_EQ(catalog.refusal(), "an icon has none of the sizes of Icon");
  }
  {
    Catalog catalog(CAR_MACOS);
    catalog.sizes("Icon", {}, {{32, 32, 1}});
    catalog.icon("Icon", one, 16);
    CHECK_EQ(catalog.refusal(), "an icon has none of the sizes of Icon");
  }
  {
    Catalog catalog(CAR_MACOS);
    catalog.sizes("Icon", {}, {{16, 16, 1}, {32, 32, 2}});
    catalog.icon("Icon", one, 16);
    CHECK_EQ(catalog.refusal(), "a size of the icon Icon has no bitmap");
  }
  const std::string invalid[] = {std::string(256, 'x'), "a\xff"};
  for (std::string CarOptions::*text :
       {&CarOptions::producer, &CarOptions::deploymentTarget,
        &CarOptions::thinning})
    for (const std::string &value : invalid) {
      CarOptions options = makeOptions(CAR_MACOS);
      options.*text = value;
      CarWriter writer(options);
      std::string error;
      CHECK(writer.addColor("A", {}, makeColor(1), error));
      compress::MemorySink sink;
      CHECK(!writer.write(sink, error));
      CHECK_EQ(error, "a text of the metadata is too long or not UTF-8");
    }
}

TEST("an image and an icon of one name, and an icon that is only dark") {
  Catalog catalog(CAR_IOS);
  catalog.sizes("A", {{CAR_IDIOM, 1}}, {{16, 16, 1}});
  catalog.icon("A", {{CAR_SCALE, 1},
                     {CAR_IDIOM, 1},
                     {CAR_DIMENSION2, 1},
                     {CAR_APPEARANCE, 1}},
               16);
  catalog.bitmap("A", {{CAR_SCALE, 1}}, makeBitmap(4, 4));
  // The facet is that of the image.
  CHECK_CONTAINS(list(catalog.write()), "part=181 ");
  std::string error;
  CHECK(!catalog.writer.addData("A", {}, {{}, "public.data"}, error));
  CHECK_EQ(error, "two kinds of assets have the name A");
}

TEST("the facet of a color and an icon of one name is the icon's") {
  Catalog catalog(CAR_MACOS);
  catalog.color("A", {}, 1);
  catalog.sizes("A", {}, {{16, 16, 1}});
  catalog.icon("A", {{CAR_SCALE, 1}, {CAR_DIMENSION2, 1}}, 16);
  CHECK_CONTAINS(list(catalog.write()), "part=220 ");
}

TEST("the name of an asset has a limit") {
  const std::string longest(4096, 'x');
  Catalog catalog(CAR_MACOS);
  catalog.bitmap(longest, {{CAR_SCALE, 1}}, makeBitmap(4, 4));
  const util::Bytes file = catalog.write();
  CHECK_CONTAINS(list(file), " '" + longest + "'\n");
  const archive::MemorySource source(file);
  CarReader reader(source);
  std::string error;
  CHECK(reader.open(error));
  CHECK_EQ(error, "");

  // The second one has 2800 bytes, but 4200 when it is decomposed.
  std::string umlauts;
  for (int i = 0; i < 1400; ++i)
    umlauts += "\u00fc";
  for (const std::string &name : {longest + "x", umlauts}) {
    CHECK(!catalog.writer.addBitmap(name, {{CAR_SCALE, 1}}, makeBitmap(4, 4),
                                    error));
    CHECK_EQ(error, "the name of an asset is longer than 4096 bytes: " + name);
  }
}

namespace {

// Finds the one place that has the bytes.
size_t findBytes(const util::Bytes &file, const util::Bytes &bytes) {
  const auto found =
      std::search(file.begin(), file.end(), bytes.begin(), bytes.end());
  REQUIRE(found != file.end());
  REQUIRE(std::search(found + 1, file.end(), bytes.begin(), bytes.end()) ==
          file.end());
  return static_cast<size_t>(found - file.begin());
}

size_t getTableEntry(const util::Bytes &file, uint32_t block) {
  return util::readBE32(&file[16]) + 4 + 8 * block;
}

size_t getOffset(const util::Bytes &file, uint32_t block) {
  return util::readBE32(&file[getTableEntry(file, block)]);
}

archive::BomTree readTree(const util::Bytes &file, const std::string &name) {
  const archive::MemorySource source(file);
  archive::BomStoreReader reader(source);
  archive::BomTree tree;
  std::string error;
  if (!reader.open(16, error) ||
      !reader.readTree(reader.findVariable(name), 1024, tree, error))
    FAIL("cannot read the tree: " + error);
  return tree;
}

} // unnamed namespace

TEST("the script finds one wrong value in a catalog") {
  Catalog catalog(CAR_IOS);
  catalog.sizes("AppIcon", {}, {{20, 20, 1}, {30, 30, 2}});
  catalog.icon("AppIcon", {{CAR_SCALE, 1}, {CAR_DIMENSION2, 1}}, 20);
  catalog.icon("AppIcon", {{CAR_SCALE, 1}, {CAR_DIMENSION2, 2}}, 30);
  catalog.bitmap("A", {{CAR_SCALE, 1}}, makeBitmap(50, 40, false));
  catalog.color("B", {{CAR_APPEARANCE, 1}}, 1);
  catalog.color("B", {}, 1);
  const util::Bytes file = catalog.write();
  CHECK_EQ(harness::checkCar(file).error, "");

  // The name is in the header of the rendition of A.
  const size_t rendition = findBytes(file, util::toBytes("image.png")) - 40;
  const uint32_t tlvs = util::readLE32(&file[rendition + 168]);
  const uint32_t length = util::readLE32(&file[rendition + 180]);
  const size_t envelope = rendition + 184 + tlvs;

  const auto check = [&](size_t position, uint8_t value,
                         const std::string &error) {
    util::Bytes changed = file;
    CHECK(changed[position] != value);
    changed[position] = value;
    CHECK_EQ(harness::checkCar(changed).error, error);
  };
  const std::string image = "rendition 'image.png' (layout 12): ";
  const size_t slices = rendition + 184 + 8;
  check(slices + 12, 51, image + "a slice is outside of the image");
  check(slices + 4, 1, image + "a slice is outside of the image");
  check(envelope + 4, 2, image + "marked as opaque with alpha");
  check(envelope + 4, 1, image + "chunk");
  check(envelope + 12, file[envelope + 12] + 1, image + "size of the envelope");
  check(envelope + 16 + 9, 255, image + "gzip header");
  check(rendition + 12, 51, image + "TLV of the metrics");
  check(envelope - 4, 199, image + "bytes of a row");
  check(rendition + 28, 2, image + "color space");
  check(rendition + 4 + 4, 1, image + "flags 0x1");
  // The number of the dark appearance, in its table.
  const size_t dark = findBytes(file, util::toBytes("UIAppearanceDark"));
  check(dark + 16, 2, "appearance UIAppearanceDark with the number 2");
  // The mask of the scale of the first identifier, 5802.
  const size_t masks =
      getOffset(file, readTree(file, "BITMAPKEYS").entries[0].value);
  check(masks + 16 + 8, 0, "BITMAPKEYS: mask 0x0 of the attribute 12 of 5802");
  // The index of an icon size.
  const size_t sizes = findBytes(file, util::toBytes("SISM"));
  check(sizes + 32, 3, "sizes 'AppIcon': there is no image 3");
  check(sizes + 24, 31, "sizes 'AppIcon': image 2 has 30x30 pixels");

  // A gzip stream without its last 16 bytes; every length agrees.
  util::Bytes truncated = file;
  for (uint32_t block = 1;; ++block) {
    const size_t entry = getTableEntry(file, block);
    if (util::readBE32(&file[entry]) != rendition)
      continue;
    util::writeBE32(&truncated[entry + 4],
                    util::readBE32(&file[entry + 4]) - 16);
    break;
  }
  std::fill_n(&truncated[envelope + length - 16], 16, uint8_t(0));
  util::writeLE32(&truncated[rendition + 180], length - 16);
  util::writeLE32(&truncated[envelope + 12], length - 16 - 16);
  CHECK_CONTAINS(harness::checkCar(truncated).error, image + "gzip: ");

  // Two renditions with one key: its block and the copy behind the leaf.
  util::Bytes repeated = file;
  const archive::BomTree tree = readTree(file, "RENDITIONS");
  const util::Bytes &key = tree.entries[0].key;
  const util::Bytes &second = tree.entries[1].key;
  std::copy(key.begin(), key.end(),
            repeated.begin() + getOffset(file, tree.entries[1].number));
  util::Bytes copies = key;
  util::append(copies, second);
  std::copy(key.begin(), key.end(),
            repeated.begin() + findBytes(file, copies) + key.size());
  CHECK_CONTAINS(harness::checkCar(repeated).error,
                 "RENDITIONS: order of the keys in the node ");

  // The dark color, the last key, with an appearance that has no name.
  util::Bytes unnamed = file;
  const util::Bytes &last = tree.entries.back().key;
  CHECK_EQ(util::readLE16(&last[0]), 1);
  util::writeLE16(&unnamed[getOffset(file, tree.entries.back().number)], 3);
  copies = tree.entries[tree.entries.size() - 2].key;
  const size_t before = copies.size();
  util::append(copies, last);
  util::writeLE16(&unnamed[findBytes(file, copies) + before], 3);
  CHECK_CONTAINS(harness::checkCar(unnamed).error,
                 "the renditions have [0, 3]");
}
