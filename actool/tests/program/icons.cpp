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
 *  exception for OpenSSL; see actool/COPYING.                         *
 ***********************************************************************/

#include <string>
#include <unistd.h>
#include <vector>

#include "common/base/plist/plist.h"
#include "common/formats/image/png.h"
#include "harness/catalog.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

// App icons: Assets.car, the files next to it and the partial Info.plist.

using harness::compile;
using harness::compileFor;
using harness::describe;
using harness::entry;
using harness::makeGroup;
using harness::path;
using harness::read;
using harness::write;

namespace {

std::string png(uint32_t size, uint8_t red = 10) {
  image::Bitmap bitmap;
  bitmap.width = bitmap.height = size;
  bitmap.channels = 4;
  for (uint32_t i = 0; i < size * size; ++i)
    bitmap.samples8.insert(bitmap.samples8.end(), {red, 20, 30, 255});
  util::Bytes data;
  std::string error;
  REQUIRE(image::encodePng(bitmap, image::PNG_ENCODE_PLAIN, data, error));
  return std::string(data.begin(), data.end());
}

// A PNG of one color, which a cICP chunk says to be Display P3.
std::string p3png(uint32_t size) {
  std::string result = png(size, 200);
  result.insert(33, std::string("\x00\x00\x00\x04"
                                "cICP\x0c\x0d\x00\x01\x6e\x03\xe3\xef",
                                16));
  return result;
}

std::string sized(const std::string &idiom, const std::string &size,
                  const std::string &scale, const std::string &name,
                  const std::string &gamut = "") {
  return "{\"idiom\":\"" + idiom + "\",\"size\":\"" + size + "x" + size +
         "\",\"scale\":\"" + scale + "\",\"filename\":\"" + name + "\"" +
         (gamut.empty() ? "" : ",\"display-gamut\":\"" + gamut + "\"") + "}";
}

void iconSet(const std::vector<std::string> &entries) {
  harness::makeSet("A.xcassets/AppIcon.appiconset", "images", entries);
}

void file(const std::string &name, const std::string &content) {
  write("A.xcassets/AppIcon.appiconset/" + name, content);
}

std::string single(const std::string &name, const std::string &values = "") {
  return entry("\"platform\":\"ios\",\"size\":\"1024x1024\"" +
               (name.empty() ? "" : ",\"filename\":\"" + name + "\"") +
               values);
}

std::string mac(const std::string &size, const std::string &scale,
                const std::string &name) {
  return "{\"idiom\":\"mac\",\"size\":\"" + size + "\",\"scale\":\"" + scale +
         "\",\"filename\":\"" + name + "\"}";
}

harness::Result build(const std::string &platform, const std::string &target,
                      std::vector<std::string> extra = {}) {
  extra.insert(extra.end(), {"--app-icon", "AppIcon",
                             "--output-partial-info-plist",
                             path("out/partial.plist")});
  return compileFor(platform, target, extra);
}

// The types of the elements of an .icns file.
std::string elements(const std::string &data) {
  std::string types;
  for (size_t at = 8; at + 8 <= data.size();) {
    types += data.substr(at, 4) + " ";
    size_t length = 0;
    for (size_t i = 4; i < 8; ++i)
      length = length << 8 | static_cast<unsigned char>(data[at + i]);
    REQUIRE(length >= 8);
    at += length;
  }
  return types;
}

bool exists(const std::string &name) { return ut::pathExists(path(name)); }

} // unnamed namespace

TEST("an app icon of one size for iOS") {
  makeGroup("A.xcassets");
  iconSet({single("a.png")});
  file("a.png", png(1024));
  const harness::Result result = build(
      "iphoneos", "15.0",
      {"--target-device", "iphone", "--target-device", "ipad"});
  CHECK_EQ(result.status, 0);
  CHECK_CONTAINS(describe("AppIcon"), "idiom=1 ");
  CHECK_CONTAINS(describe("AppIcon"), "idiom=2 ");

  unsigned width = 0, height = 0;
  const std::string phone = read("out/AppIcon60x60@2x.png");
  REQUIRE(image::readPngSize(
      reinterpret_cast<const uint8_t *>(phone.data()), phone.size(), width,
      height));
  CHECK_EQ(width, 120u);
  CHECK(exists("out/AppIcon76x76@2x~ipad.png"));

  const std::string partial = read("out/partial.plist");
  for (const char *text : {"CFBundleIcons~ipad", "CFBundlePrimaryIcon",
                           "AppIcon60x60", "AppIcon76x76", "CFBundleIconName"})
    CHECK_CONTAINS(partial, text);
}

TEST("--standalone-icon-behavior none writes no icon files") {
  makeGroup("A.xcassets");
  iconSet({single("a.png")});
  file("a.png", png(1024));
  const harness::Result result =
      build("iphoneos", "17.0",
            {"--target-device", "iphone", "--standalone-icon-behavior",
             "none"});
  CHECK_EQ(result.status, 0);
  CHECK_CONTAINS(describe("AppIcon"), "idiom=1 ");
  CHECK(!exists("out/AppIcon60x60@2x.png"));
  const std::string partial = read("out/partial.plist");
  CHECK_CONTAINS(partial, "CFBundleIconName");
  CHECK_NOT_CONTAINS(partial, "CFBundleIconFiles");
}

TEST("a file of the size of an icon is copied next to Assets.car") {
  makeGroup("A.xcassets");
  iconSet({"{\"idiom\":\"iphone\",\"size\":\"60x60\",\"scale\":\"2x\","
           "\"filename\":\"a.png\"}"});
  // A chunk that a PNG encoder of actool does not write.
  std::string content = png(120);
  content.insert(33, std::string("\x00\x00\x00\x01tESt\x00\x43\x13\x35\x06",
                                 13));
  file("a.png", content);
  build("iphoneos", "15.0", {"--target-device", "iphone"});
  CHECK_EQ(read("out/AppIcon60x60@2x.png"), content);
}

TEST("an app icon for macOS is in an .icns file, too") {
  makeGroup("A.xcassets");
  iconSet({mac("16x16", "1x", "a.png"), mac("512x512", "2x", "b.png")});
  file("a.png", png(16));
  file("b.png", png(1024));

  CHECK_EQ(build("macosx", "13.0").status, 0);
  CHECK_EQ(elements(read("out/AppIcon.icns")), "ic13 ic11 ic04 ic07 ");
  CHECK_CONTAINS(read("out/partial.plist"), "CFBundleIconFile");

  CHECK_EQ(build("macosx", "10.12").status, 0);
  CHECK_EQ(elements(read("out/AppIcon.icns")),
           "ic12 ic07 ic13 ic08 ic04 ic14 ic09 ic05 ic10 ic11 ");
}

TEST("an app icon without files is left out without a message") {
  makeGroup("A.xcassets");
  iconSet({single("")});
  const harness::Result result = build("iphoneos", "15.0");
  CHECK_EQ(result.status, 0);
  CHECK_NOT_CONTAINS(result.out, "AppIcon");
  CHECK_NOT_CONTAINS(read("out/partial.plist"), "CFBundle");
  CHECK(!exists("out/AppIcon60x60@2x.png"));
}

TEST("an app icon for another platform is an error for iOS") {
  makeGroup("A.xcassets");
  iconSet({mac("16x16", "1x", "a.png")});
  file("a.png", png(16));
  const harness::Result result = build("iphoneos", "15.0");
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.out, "did not have any applicable content.");

  CHECK_CONTAINS(compileFor("iphoneos", "15.0", {"--app-icon", "Other"}).out,
                 "app icon set, or icon stack named  \"Other\".");
}

TEST("a file of the wrong size is left out of an app icon") {
  makeGroup("A.xcassets");
  iconSet({mac("16x16", "1x", "a.png"), mac("32x32", "1x", "b.png")});
  file("a.png", png(17));
  file("b.png", png(32));
  const harness::Result result = build("macosx", "13.0");
  CHECK_EQ(result.status, 0);
  CHECK_CONTAINS(result.out,
                 "AppIcon.appiconset/a.png is 17x17 but should be 16x16.");
}

TEST("an image set and an app icon of one name") {
  makeGroup("A.xcassets");
  iconSet({single("a.png")});
  file("a.png", png(1024));
  harness::makeSet("A.xcassets/AppIcon.imageset", "images",
                   {entry("\"scale\":\"1x\",\"filename\":\"b.png\"")});
  write("A.xcassets/AppIcon.imageset/b.png", png(2));
  CHECK_EQ(build("iphoneos", "15.0").status, 0);
  CHECK_CONTAINS(describe("AppIcon"), "b.png");
  CHECK_CONTAINS(describe("AppIcon"), "a.png");
}

TEST("a color and an app icon of one name") {
  makeGroup("A.xcassets");
  iconSet({mac("16x16", "1x", "a.png")});
  file("a.png", png(16));
  harness::makeSet("A.xcassets/AppIcon.colorset", "colors",
                   {entry(harness::color("1"))});
  CHECK_EQ(build("macosx", "13.0").status, 0);
  CHECK_CONTAINS(describe("AppIcon"), "a.png");
}

TEST("Mac Catalyst keeps only the plain icon") {
  makeGroup("A.xcassets");
  iconSet({single("a.png"),
           single("b.png",
                  ",\"appearances\":[{\"appearance\":\"luminosity\","
                  "\"value\":\"dark\"}]")});
  file("a.png", png(1024));
  file("b.png", png(1024, 200));
  CHECK_EQ(build("macosx", "14.0", {"--ui-framework-family", "uikit",
                                    "--target-device", "ipad"})
               .status,
           0);
  CHECK_CONTAINS(describe("AppIcon"), "a.png");
  CHECK_NOT_CONTAINS(describe("AppIcon"), "b.png");
  CHECK(exists("out/AppIcon.icns"));
}

TEST("an icon whose image cannot be decoded counts for nothing") {
  makeGroup("A.xcassets");
  iconSet({single("a.png")});
  std::string content = png(1024);
  content[content.size() - 20] ^= 1; // in the image data
  file("a.png", content);
  harness::makeSet("A.xcassets/C.colorset", "colors",
                   {entry(harness::color("1"))});
  const harness::Result result =
      build("iphoneos", "15.0", {"--skip-unsupported", "--notices"});
  CHECK_EQ(result.status, 0);
  CHECK_CONTAINS(result.out, "A 1024x1024 app store icon is required");
  CHECK_NOT_CONTAINS(read("out/partial.plist"), "CFBundle");
  CHECK(!exists("out/AppIcon60x60@2x.png"));
}

TEST("entries of an app icon with a locale or a language direction") {
  makeGroup("A.xcassets");
  iconSet({single("z.png"), single("a.png", ",\"locale\":\"fr\"")});
  file("z.png", png(1024));
  file("a.png", png(1024, 200));
  harness::Result result = build("iphoneos", "15.0");
  CHECK_EQ(result.status, 0);
  CHECK_CONTAINS(result.out, "has an unassigned child.");
  CHECK_CONTAINS(describe("AppIcon"), "z.png");
  CHECK_NOT_CONTAINS(describe("AppIcon"), "a.png");

  iconSet({single("a.png", ",\"locale\":\"fr\"")});
  result = build("iphoneos", "15.0");
  CHECK_EQ(result.status, 0);
  CHECK_NOT_CONTAINS(read("out/partial.plist"), "CFBundle");

  iconSet({single("z.png"),
           single("a.png", ",\"language-direction\":\"right-to-left\"")});
  result = build("iphoneos", "15.0");
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.out, "an icon for a language direction");
  CHECK_EQ(build("iphoneos", "15.0", {"--skip-unsupported"}).status, 0);
  CHECK_NOT_CONTAINS(describe("AppIcon"), "a.png");

  // Nothing is left of the set, which is reported already.
  iconSet({single("a.png", ",\"language-direction\":\"right-to-left\"")});
  result = build("iphoneos", "15.0", {"--skip-unsupported"});
  CHECK_EQ(result.status, 0);
  CHECK_NOT_CONTAINS(result.out, "applicable content");
}

TEST("an app icon for Display P3 next to one for sRGB") {
  makeGroup("A.xcassets");
  iconSet({sized("iphone", "60", "2x", "p.png", "display-P3"),
           sized("iphone", "60", "2x", "s.png", "sRGB"),
           sized("ipad", "76", "2x", "i.png", "sRGB")});
  file("p.png", p3png(120));
  file("s.png", png(120));
  file("i.png", png(152));
  const harness::Result result = build(
      "iphoneos", "15.0",
      {"--target-device", "iphone", "--target-device", "ipad"});
  CHECK_EQ(result.status, 0);
  CHECK_CONTAINS(describe("AppIcon"), "gamut=1 : p.png");
  CHECK_CONTAINS(describe("AppIcon"), "s.png");
  // The file is the one for sRGB, and the iPad's name has no ~ipad.
  CHECK_EQ(read("out/AppIcon60x60@2x.png"), png(120));
  CHECK(exists("out/AppIcon76x76@2x.png"));
  CHECK(!exists("out/AppIcon76x76@2x~ipad.png"));
  CHECK_CONTAINS(read("out/partial.plist"), "AppIcon76x76");
}

TEST("an app icon only for Display P3") {
  makeGroup("A.xcassets");
  iconSet({sized("iphone", "60", "2x", "p.png", "display-P3")});
  file("p.png", p3png(120));
  harness::Result result = build("iphoneos", "15.0");
  CHECK_EQ(result.status, 0);
  // A copy in sRGB, and no file next to Assets.car.
  CHECK_CONTAINS(describe("AppIcon"), "scale=2 idiom=1 : p.png");
  CHECK_CONTAINS(describe("AppIcon"), "scale=2 idiom=1 gamut=1 : p.png");
  CHECK(!exists("out/AppIcon60x60@2x.png"));
  CHECK_NOT_CONTAINS(read("out/partial.plist"), "CFBundleIconFiles");
  CHECK_CONTAINS(read("out/partial.plist"), "CFBundleIconName");

  // Catalyst has no gamut and takes the colors in sRGB.
  iconSet({sized("ipad", "76", "2x", "i.png", "display-P3")});
  file("i.png", p3png(152));
  result = build("macosx", "13.0",
                 {"--ui-framework-family", "uikit", "--target-device", "ipad"});
  CHECK_EQ(result.status, 0);
  CHECK_NOT_CONTAINS(describe("AppIcon"), "gamut=1");

  // macOS writes the copy into the .icns file.
  iconSet({"{\"idiom\":\"mac\",\"size\":\"16x16\",\"scale\":\"1x\","
           "\"filename\":\"m.png\",\"display-gamut\":\"display-P3\"}"});
  file("m.png", p3png(16));
  result = build("macosx", "13.0");
  CHECK_EQ(result.status, 0);
  CHECK(exists("out/AppIcon.icns"));
}

TEST("an app store icon with a gamut is not assigned") {
  makeGroup("A.xcassets");
  iconSet({sized("iphone", "60", "2x", "p.png"),
           sized("ios-marketing", "1024", "1x", "a.png", "sRGB")});
  file("p.png", png(120));
  file("a.png", png(1024));
  const harness::Result result = build("iphoneos", "15.0");
  CHECK_EQ(result.status, 0);
  CHECK_CONTAINS(result.out, "has an unassigned child.");
  CHECK_CONTAINS(result.out, "A 1024x1024 app store icon is required");
}

TEST("the icon files of an earlier run are removed") {
  makeGroup("A.xcassets");
  iconSet({mac("16x16", "1x", "a.png")});
  file("a.png", png(16));
  CHECK_EQ(build("macosx", "13.0").status, 0);
  CHECK(exists("out/AppIcon.icns"));
  iconSet({"{\"idiom\":\"mac\",\"size\":\"16x16\",\"scale\":\"1x\"}"});
  CHECK_EQ(build("macosx", "13.0").status, 0);
  CHECK(!exists("out/AppIcon.icns"));
}

TEST("the .icns of another app icon stays, with a message") {
  makeGroup("A.xcassets");
  iconSet({mac("16x16", "1x", "a.png")});
  file("a.png", png(16));
  CHECK_EQ(build("macosx", "13.0").status, 0);
  CHECK_NOT_CONTAINS(build("macosx", "13.0").out, "not selected");
  const harness::Result result =
      compileFor("macosx", "13.0", {"--app-icon", "Other"});
  CHECK(exists("out/AppIcon.icns"));
  CHECK_CONTAINS(result.out, "\"AppIcon.icns\" in the output directory");
}

TEST("a file that many places of an app icon name is read once") {
  makeGroup("A.xcassets");
  iconSet({mac("16x16", "1x", "a.png"), mac("32x32", "1x", "a.png"),
           mac("128x128", "1x", "a.png"), mac("256x256", "1x", "a.png"),
           mac("512x512", "1x", "a.png")});
  // Five reads would pass the limit for all files of a run.
  file("a.png", png(16));
  REQUIRE(truncate(path("A.xcassets/AppIcon.appiconset/a.png").c_str(),
                   250u << 20) == 0);
  const harness::Result result = build("macosx", "13.0");
  CHECK_NOT_CONTAINS(result.out, "too large");
  CHECK_CONTAINS(result.out, "but should be 512x512.");
}

TEST("the icons for CarPlay are in Assets.car only") {
  makeGroup("A.xcassets");
  iconSet({single("a.png"), sized("car", "60", "2x", "c.png"),
           sized("car", "60", "3x", "d.png")});
  file("a.png", png(1024));
  file("c.png", png(120));
  file("d.png", png(180));
  harness::Result result = build("iphoneos", "15.0",
                                 {"--target-device", "iphone"});
  CHECK_EQ(result.status, 0);
  CHECK_CONTAINS(describe("AppIcon"), "scale=2 idiom=4 : c.png");
  CHECK_CONTAINS(describe("AppIcon"), "scale=3 idiom=4 : d.png");

  // Catalyst leaves them out without a word.
  result = build("macosx", "13.0",
                 {"--ui-framework-family", "uikit", "--target-device", "ipad"});
  CHECK_EQ(result.status, 0);
  CHECK_NOT_CONTAINS(describe("AppIcon"), "idiom=4");

  // Alone they give no files and do not count as any of the required icons.
  iconSet({sized("car", "60", "2x", "c.png")});
  result = build("iphoneos", "15.0", {"--target-device", "iphone"});
  CHECK_EQ(result.status, 0);
  CHECK_CONTAINS(result.out, "A 60x60@2x app icon is required");
  CHECK_CONTAINS(result.out, "A 1024x1024 app store icon is required");
  CHECK(!exists("out/AppIcon60x60@2x.png"));
}

TEST("an icon for CarPlay of another size or with a gamut is not assigned") {
  makeGroup("A.xcassets");
  iconSet({single("a.png"), sized("car", "40", "2x", "c.png"),
           sized("car", "60", "2x", "d.png", "sRGB")});
  file("a.png", png(1024));
  file("c.png", png(80));
  file("d.png", png(120));
  const harness::Result result = build("iphoneos", "15.0");
  CHECK_EQ(result.status, 0);
  CHECK_CONTAINS(result.out, "has 2 unassigned children.");
  CHECK_NOT_CONTAINS(describe("AppIcon"), "idiom=4");
}

TEST("an alternate app icon is in Assets.car and in the Info.plist keys") {
  makeGroup("A.xcassets");
  iconSet({single("a.png")});
  file("a.png", png(1024));
  harness::makeSet("A.xcassets/Night.appiconset", "images",
                   {single("n.png")});
  write("A.xcassets/Night.appiconset/n.png", png(1024, 90));
  harness::makeSet("A.xcassets/Empty.appiconset", "images", {single("")});

  const std::vector<std::string> devices = {"--target-device", "iphone",
                                            "--target-device", "ipad"};
  std::vector<std::string> args = devices;
  args.insert(args.end(), {"--alternate-app-icon", "Night",
                           "--alternate-app-icon", "Empty",
                           "--alternate-app-icon", "Missing"});
  const harness::Result result = build("iphoneos", "17.0", args);
  CHECK_EQ(result.status, 0);
  // As Apple's actool: not a word about the two without content.
  CHECK(result.out.find("Empty") == std::string::npos);
  CHECK(result.out.find("Missing") == std::string::npos);
  CHECK_CONTAINS(describe("Night"), "idiom=1 ");
  CHECK(!exists("out/Night60x60@2x.png"));

  plist::Value partial;
  REQUIRE(plist::parse(read("out/partial.plist"), partial));
  for (const char *key : {"CFBundleIcons", "CFBundleIcons~ipad"}) {
    const plist::Value &alternates = partial[key]["CFBundleAlternateIcons"];
    CHECK_EQ(alternates.size(), 1u);
    CHECK_EQ(alternates["Night"]["CFBundleIconName"].string, "Night");
    CHECK_EQ(partial[key]["CFBundlePrimaryIcon"]["CFBundleIconName"].string,
             "AppIcon");
  }
}

TEST("--include-all-app-icons takes every app icon set") {
  makeGroup("A.xcassets");
  iconSet({mac("16x16", "1x", "a.png")});
  file("a.png", png(16));
  harness::makeSet("A.xcassets/Night.appiconset", "images",
                   {mac("16x16", "1x", "n.png")});
  write("A.xcassets/Night.appiconset/n.png", png(16, 90));

  CHECK_EQ(build("macosx", "13.0").status, 0);
  CHECK(describe("Night").empty());

  CHECK_EQ(build("macosx", "13.0", {"--include-all-app-icons"}).status, 0);
  CHECK(!describe("Night").empty());
  CHECK(!exists("out/Night.icns"));
  CHECK(read("out/partial.plist").find("Night") == std::string::npos);

  // Without --app-icon there are no keys to name them in.
  CHECK_EQ(compileFor("iphoneos", "17.0",
                      {"--target-device", "iphone", "--include-all-app-icons",
                       "--output-partial-info-plist",
                       path("out/partial.plist")})
               .status,
           0);
  CHECK(read("out/partial.plist").find("CFBundle") == std::string::npos);
}
