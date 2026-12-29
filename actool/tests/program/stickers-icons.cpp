/***********************************************************************
 *  OSXCross actool                                                    *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see actool/COPYING.                         *
 ***********************************************************************/

#include <string>
#include <vector>

#include "common/formats/image/png.h"
#include "harness/catalog.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

// The icons of iMessage apps. The expected files, keys and messages are those
// that Apple's actool 27.3 wrote for catalogs like these.

using harness::compileFor;
using harness::describe;
using harness::makeGroup;
using harness::path;
using harness::read;
using harness::write;

namespace {

struct Entry {
  const char *idiom, *size;
  unsigned scale, width, height;
  const char *platform;
};

// The places of the icon set of Xcode's template.
const Entry Template[] = {
    {"iphone", "29x29", 2, 58, 58, ""},
    {"iphone", "29x29", 3, 87, 87, ""},
    {"iphone", "60x45", 2, 120, 90, ""},
    {"iphone", "60x45", 3, 180, 135, ""},
    {"ipad", "29x29", 2, 58, 58, ""},
    {"ipad", "67x50", 2, 134, 100, ""},
    {"ipad", "74x55", 2, 148, 110, ""},
    {"ios-marketing", "1024x1024", 1, 1024, 1024, ""},
    {"universal", "27x20", 2, 54, 40, "ios"},
    {"universal", "27x20", 3, 81, 60, "ios"},
    {"universal", "32x24", 2, 64, 48, "ios"},
    {"universal", "32x24", 3, 96, 72, "ios"},
    {"ios-marketing", "1024x768", 1, 1024, 768, "ios"}};

std::string png(uint32_t width, uint32_t height) {
  image::Bitmap bitmap;
  bitmap.width = width;
  bitmap.height = height;
  bitmap.channels = 4;
  for (uint32_t i = 0; i < width * height; ++i)
    bitmap.samples8.insert(bitmap.samples8.end(), {10, 20, 30, 255});
  util::Bytes data;
  std::string error;
  REQUIRE(image::encodePng(bitmap, image::PNG_ENCODE_PLAIN, data, error));
  return std::string(data.begin(), data.end());
}

std::string fileName(const Entry &entry) {
  return std::string(entry.idiom) + "-" + entry.size + "-" +
         std::to_string(entry.scale) + "x.png";
}

// A.xcassets with the set "Icon" of the entries.
void makeIconSet(const std::vector<Entry> &entries) {
  makeGroup("A.xcassets");
  std::vector<std::string> list;
  for (const Entry &entry : entries) {
    std::string text = std::string("{\"idiom\":\"") + entry.idiom +
                       "\",\"size\":\"" + entry.size + "\",\"scale\":\"" +
                       std::to_string(entry.scale) + "x\",\"filename\":\"" +
                       fileName(entry) + "\"";
    if (*entry.platform)
      text += std::string(",\"platform\":\"") + entry.platform + "\"";
    list.push_back(text + "}");
    write("A.xcassets/Icon.stickersiconset/" + fileName(entry),
          png(entry.width, entry.height));
  }
  harness::makeSet("A.xcassets/Icon.stickersiconset", "images", list);
}

void makeTemplate() {
  makeIconSet({std::begin(Template), std::end(Template)});
}

harness::Result build(std::vector<std::string> extra,
                      const std::string &platform = "iphoneos") {
  extra.insert(extra.end(), {"--app-icon", "Icon",
                             "--output-partial-info-plist",
                             path("out/partial.plist")});
  return compileFor(platform, "15.0", extra);
}

bool exists(const std::string &name) {
  return ut::pathExists(path("out/" + name));
}

std::string size(const std::string &name) {
  const std::string data = read("out/" + name);
  uint32_t width = 0, height = 0;
  REQUIRE(image::readPngSize(reinterpret_cast<const uint8_t *>(data.data()),
                             data.size(), width, height));
  return std::to_string(width) + "x" + std::to_string(height);
}

} // unnamed namespace

TEST("the icon of an iMessage extension") {
  makeTemplate();
  const harness::Result result =
      build({"--stickers-icon-role", "extension"});
  CHECK_EQ(result.status, 0);
  CHECK_EQ(size("Icon60x45@2x.png"), "120x90");
  CHECK_EQ(read("out/Icon27x20@3x.png"),
           read("A.xcassets/Icon.stickersiconset/universal-27x20-3x.png"));
  for (const char *name : {"Icon29x29@2x.png", "Icon29x29@2x~ipad.png",
                           "Icon60x60@2x.png", "Icon67x50@2x~ipad.png"})
    CHECK(!exists(name));

  const std::string partial = read("out/partial.plist");
  CHECK_CONTAINS(partial, "MSMessagesExtensionStoreIconName");
  CHECK_NOT_CONTAINS(partial, "CFBundleIcons~ipad");
  size_t at = partial.find("CFBundleIconFiles");
  for (const char *name : {"Icon60x45", "Icon67x50", "Icon74x55", "Icon27x20",
                           "Icon32x24"}) {
    at = partial.find(std::string(">") + name + "<", at);
    CHECK(at != std::string::npos);
  }
  CHECK_CONTAINS(describe("Icon"), "ios-marketing-1024x768-1x.png");
}

TEST("the files of the app of an iMessage extension are scaled") {
  makeTemplate();
  const harness::Result result = build({"--stickers-icon-role", "host-app"});
  CHECK_EQ(result.status, 0);
  CHECK_EQ(size("Icon29x29@2x.png"), "58x58");
  CHECK_EQ(size("Icon29x29@2x~ipad.png"), "58x58");
  CHECK_EQ(size("Icon20x20@3x.png"), "60x60");
  CHECK_EQ(size("Icon60x60@2x.png"), "120x120");
  CHECK_EQ(size("Icon83.5x83.5@2x~ipad.png"), "167x167");
  CHECK(!exists("Icon60x45@2x.png"));

  const std::string partial = read("out/partial.plist");
  CHECK_CONTAINS(partial, "CFBundleIcons~ipad");
  CHECK_CONTAINS(partial, "Icon29x29");
  CHECK_NOT_CONTAINS(partial, "MSMessagesExtensionStoreIconName");
  CHECK_CONTAINS(describe("Icon"), "ios-marketing-1024x1024-1x.png");
}

TEST("the product type gives the role of a stickers icon") {
  makeTemplate();
  CHECK_EQ(build({"--product-type",
                  "com.apple.product-type.app-extension.messages"})
               .status,
           0);
  CHECK(exists("Icon60x45@2x.png"));
  CHECK(!exists("Icon60x60@2x.png"));
  CHECK_CONTAINS(describe("Icon"), "ios-marketing-1024x768-1x.png");
}

TEST("a stickers icon without a role is in Assets.car only") {
  makeTemplate();
  CHECK_EQ(build({}).status, 0);
  CHECK(exists("Assets.car"));
  CHECK(!exists("Icon60x45@2x.png"));
  CHECK_CONTAINS(describe("Icon"), "ios-marketing-1024x1024-1x.png");
  CHECK_CONTAINS(read("out/partial.plist"),
                 "MSMessagesExtensionStoreIconName");
}

TEST("a stickers icon of the wrong size is left out with a warning") {
  makeTemplate();
  write("A.xcassets/Icon.stickersiconset/iphone-60x45-2x.png", png(100, 100));
  const harness::Result result =
      build({"--stickers-icon-role", "extension"});
  CHECK_EQ(result.status, 0);
  CHECK_CONTAINS(result.out, "Icon.stickersiconset/iphone-60x45-2x.png is "
                             "100x100 but should be 120x90.");
  CHECK(!exists("Icon60x45@2x.png"));
  CHECK(exists("Icon60x45@3x.png"));
}

TEST("a stickers icon set without what the role needs is an error") {
  makeIconSet({{"iphone", "60x45", 2, 120, 90, ""}});
  const harness::Result result = build({"--stickers-icon-role", "host-app"});
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.out, "The stickers icon set or app icon set named "
                             "\"Icon\" did not have any applicable content.");
}

TEST("a stickers icon gives nothing for macOS") {
  makeTemplate();
  const harness::Result result =
      build({"--stickers-icon-role", "extension"}, "macosx");
  CHECK_EQ(result.status, 0);
  CHECK(!exists("Assets.car"));
  CHECK(!exists("Icon60x45@2x.png"));
}

TEST("--stickers-icon-role takes two values") {
  makeTemplate();
  const harness::Result result = build({"--stickers-icon-role", "nonsense"});
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.out, "Invalid value 'nonsense' of the argument "
                             "'--stickers-icon-role'.");
}
