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

// App icons (formats/resources/app-icon.h and icns.h). The keys and names
// are those of "xcrun actool" of Xcode 27.3, the .icns types those of
// "iconutil" except icp4 and icp5 (see icns.cpp).

#include <string>
#include <vector>

#include "common/formats/resources/app-icon.h"
#include "common/formats/resources/icns.h"
#include "test-framework/test.h"

namespace {

std::string image(const std::string &idiom, const std::string &size, int scale,
                  const std::string &file, const std::string &more = "") {
  return "{\"idiom\": \"" + idiom + "\", \"size\": \"" + size +
         "\", \"scale\": \"" + std::to_string(scale) + "x\", \"filename\": \"" +
         file + "\"" + more + "}";
}

std::vector<resources::IconImage> parse(const std::string &images) {
  std::vector<resources::IconImage> out;
  std::string error;
  REQUIRE(resources::parseIconSet("{\"images\": [" + images + "]}", out,
                                  error));
  return out;
}

std::string list(const resources::IconSelection &selection) {
  std::string out;

  for (const resources::IconSelection::File &file : selection.files)
    out += file.source + " " + file.name + file.type + " " +
           std::to_string(file.pixels) + "\n";

  return out;
}

} // unnamed namespace

TEST("a macOS icon") {
  const resources::IconSelection selection = resources::selectAppIcon(
      parse(image("mac", "16x16", 1, "a.png") + "," +
            image("mac", "16x16", 2, "b.png") + "," +
            image("mac", "512x512", 2, "c.png") + "," +
            image("mac", "128x128", 1, "../d.png") + "," +
            image("mac", "256x256", 1, "e.png", ", \"appearances\": []") +
            "," + image("iphone", "60x60", 2, "f.png")),
      "AppIcon", "macosx", false, false);
  CHECK_EQ(list(selection),
           "a.png icp4 16\nb.png ic11 32\nc.png ic10 1024\n");
  CHECK_EQ(selection.infoPlist["CFBundleIconFile"].string, "AppIcon");
  CHECK_EQ(selection.infoPlist["CFBundleIconName"].string, "AppIcon");
}

TEST("an iOS icon") {
  const std::vector<resources::IconImage> images =
      parse(image("iphone", "60x60", 2, "a.png") + "," +
            image("iphone", "60x60", 3, "b.png") + "," +
            image("ipad", "76x76", 2, "c.png") + "," +
            image("ipad", "83.5x83.5", 2, "d.png") + "," +
            image("ios-marketing", "1024x1024", 1, "e.png"));
  const resources::IconSelection selection =
      resources::selectAppIcon(images, "AppIcon", "iphoneos", true, true);
  CHECK_EQ(list(selection), "a.png AppIcon60x60@2x.png 120\n"
                            "b.png AppIcon60x60@3x.png 180\n"
                            "c.png AppIcon76x76@2x~ipad.png 152\n"
                            "d.png AppIcon83.5x83.5@2x~ipad.png 167\n");
  CHECK(!selection.needsScaling);
  const plist::Value &pad =
      selection.infoPlist["CFBundleIcons~ipad"]["CFBundlePrimaryIcon"];
  CHECK_EQ(pad["CFBundleIconFiles"].size(), size_t(3));
  CHECK_EQ(pad["CFBundleIconFiles"][0].string, "AppIcon60x60");
  CHECK_EQ(pad["CFBundleIconName"].string, "AppIcon");
  const plist::Value &phone =
      selection.infoPlist["CFBundleIcons"]["CFBundlePrimaryIcon"];
  CHECK_EQ(phone["CFBundleIconFiles"].size(), size_t(1));
}

TEST("a single large picture for iOS") {
  const resources::IconSelection selection = resources::selectAppIcon(
      parse("{\"idiom\": \"universal\", \"platform\": \"ios\", "
            "\"size\": \"1024x1024\", \"filename\": \"a.png\"}"),
      "AppIcon", "iphoneos", true, true);
  CHECK(selection.files.empty());
  CHECK(selection.needsScaling);
  CHECK_EQ(selection.infoPlist.size(), size_t(0));
}

TEST("an icon set that is not valid") {
  std::vector<resources::IconImage> images;
  std::string error;
  CHECK(!resources::parseIconSet("{}", images, error));
  CHECK_EQ(error, "Contents.json of the icon set is not valid");
}

TEST("icns files") {
  const std::string out =
      resources::writeIcns({{"ic07", "abc"}, {"ic13", "de"}});
  CHECK_EQ(out, std::string("icns\0\0\0\x1d"
                            "ic07\0\0\0\x0b"
                            "abc"
                            "ic13\0\0\0\x0a"
                            "de",
                            29));
  unsigned width = 0;
  unsigned height = 0;
  CHECK(resources::getPngSize(std::string("\x89PNG\r\n\x1a\n\0\0\0\x0d"
                                          "IHDR\0\0\x01\0\0\0\0\x20",
                                          24),
                              width, height));
  CHECK_EQ(width, 256u);
  CHECK_EQ(height, 32u);
  CHECK(!resources::getPngSize("GIF89a", width, height));
}

TEST("the planes of an ARGB icon element") {
  // Alpha: four equal bytes. Red: two equal bytes and two that differ.
  const std::vector<unsigned char> rgba = {1, 9, 0, 200, 1, 9, 1, 200,
                                           2, 9, 2, 200, 3, 9, 3, 200};
  const std::string expected("ARGB"
                             "\x81\xc8"         // A: 4 x 200
                             "\x03\x01\x01\x02\x03" // R
                             "\x81\x09"         // G
                             "\x03\x00\x01\x02\x03", // B
                             18);
  CHECK_EQ(resources::encodeIcnsArgb(rgba), expected);

  // A run has at most 130 bytes.
  const std::string flat =
      resources::encodeIcnsArgb(std::vector<unsigned char>(4 * 131));
  CHECK_EQ(flat.size(), size_t(4 + 4 * 4));
  CHECK_EQ(flat.substr(4, 4), std::string("\xff\x00\x00\x00", 4));
}
