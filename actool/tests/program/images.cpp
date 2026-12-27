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

#include "common/formats/archive/file-source.h"
#include "common/formats/image/car-format.h"
#include "common/formats/image/png.h"
#include "harness/catalog.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

// Images: slices, JPEG, Display P3 and what is written next to Assets.car.

using harness::compile;
using harness::compileFor;
using harness::describe;
using harness::entry;
using harness::makeGroup;
using harness::path;
using harness::read;
using harness::write;

namespace {

// A gray JPEG of 8x8 pixels, made with cjpeg.
const char Jpeg[] =
    "\xff\xd8\xff\xe0\x00\x10\x4a\x46\x49\x46\x00\x01\x01\x00\x00\x01"
    "\x00\x01\x00\x00\xff\xdb\x00\x43\x00\x08\x06\x06\x07\x06\x05\x08"
    "\x07\x07\x07\x09\x09\x08\x0a\x0c\x14\x0d\x0c\x0b\x0b\x0c\x19\x12"
    "\x13\x0f\x14\x1d\x1a\x1f\x1e\x1d\x1a\x1c\x1c\x20\x24\x2e\x27\x20"
    "\x22\x2c\x23\x1c\x1c\x28\x37\x29\x2c\x30\x31\x34\x34\x34\x1f\x27"
    "\x39\x3d\x38\x32\x3c\x2e\x33\x34\x32\xff\xc0\x00\x0b\x08\x00\x08"
    "\x00\x08\x01\x01\x11\x00\xff\xc4\x00\x14\x00\x01\x00\x00\x00\x00"
    "\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x08\xff\xc4\x00\x14"
    "\x10\x01\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00"
    "\x00\x00\xff\xda\x00\x08\x01\x01\x00\x00\x3f\x00\x3f\xbf\xff\xd9";

std::string jpeg() { return std::string(Jpeg, sizeof(Jpeg) - 1); }

// The JPEG with an Exif orientation.
std::string turnedJpeg(char orientation) {
  std::string exif("\xff\xe1\x00\x22"
                   "Exif\x00\x00MM\x00\x2a\x00\x00\x00\x08\x00\x01"
                   "\x01\x12\x00\x03\x00\x00\x00\x01\x00\x00\x00\x00"
                   "\x00\x00\x00\x00",
                   36);
  exif[29] = orientation;
  return jpeg().substr(0, 2) + exif + jpeg().substr(2);
}

// A PNG whose pixel at x and y has the red x and the green y.
std::string grid(uint32_t width, uint32_t height) {
  image::Bitmap bitmap;
  bitmap.width = width;
  bitmap.height = height;
  bitmap.channels = 4;
  for (uint32_t y = 0; y < height; ++y)
    for (uint32_t x = 0; x < width; ++x)
      bitmap.samples8.insert(bitmap.samples8.end(),
                             {static_cast<uint8_t>(x), static_cast<uint8_t>(y),
                              0, 255});
  util::Bytes png;
  std::string error;
  REQUIRE(image::encodePng(bitmap, image::PNG_ENCODE_PLAIN, png, error));
  return std::string(png.begin(), png.end());
}

// A red of 200 in Display P3, which a cICP chunk after IHDR names.
std::string displayP3() {
  image::Bitmap bitmap;
  bitmap.width = bitmap.height = 1;
  bitmap.channels = 4;
  bitmap.samples8 = {200, 0, 0, 255};
  util::Bytes png;
  std::string error;
  REQUIRE(image::encodePng(bitmap, image::PNG_ENCODE_PLAIN, png, error));
  std::string result(png.begin(), png.end());
  result.insert(33, std::string("\x00\x00\x00\x04"
                                "cICP\x0c\x0d\x00\x01\x6e\x03\xe3\xef",
                                16));
  return result;
}

void imageSet(const std::string &name,
              const std::vector<std::string> &entries) {
  harness::makeSet("A.xcassets/" + name + ".imageset", "images", entries);
}

void file(const std::string &set, const std::string &name,
          const std::string &content) {
  write("A.xcassets/" + set + ".imageset/" + name, content);
}

std::string at(const std::string &scale, const std::string &name,
               const std::string &values = "") {
  return entry("\"scale\":\"" + scale + "\",\"filename\":\"" + name + "\"" +
               (values.empty() ? "" : "," + values));
}

std::string numbers(const util::Bytes &data) {
  std::string text;
  for (size_t i = 0; i + 4 <= data.size(); i += 4)
    text += (i ? "," : "") + std::to_string(util::readLE32(&data[i]));
  return text;
}

// The renditions of out/Assets.car: format, size, flags, the slices and the
// orientation, and the red and green of the first and last pixel.
std::vector<std::string> renditions() {
  archive::FileSource source;
  std::string error;
  REQUIRE(source.open(path("out/Assets.car"), error));
  image::CarReader reader(source);
  REQUIRE(reader.open(error));

  std::vector<std::string> lines;
  for (const image::CarRendition &rendition : reader.getRenditions()) {
    std::string line = rendition.format + " " +
                       std::to_string(rendition.width) + "x" +
                       std::to_string(rendition.height) + " flags=" +
                       std::to_string(rendition.flags);
    for (const image::CarTlv &tlv : rendition.tlvs) {
      if (tlv.tag == image::car::TLV_SLICES)
        line += " slices=" + numbers(tlv.value);
      if (tlv.tag == image::car::TLV_ORIENTATION)
        line += " turned=" + numbers(tlv.value);
    }
    util::Bytes data;
    bool decoded = false;
    REQUIRE(reader.readData(rendition, data, decoded, error));
    if (decoded && rendition.format == "ARGB") {
      const size_t last = data.size() - 4;
      line += " pixels=" + std::to_string(data[2]) + "," +
              std::to_string(data[1]) + " " + std::to_string(data[last + 2]) +
              "," + std::to_string(data[last + 1]);
    }
    lines.push_back(line);
  }
  return lines;
}

std::string allRenditions() {
  std::string text;
  for (const std::string &line : renditions())
    text += line + "\n";
  return text;
}

} // unnamed namespace

TEST("sliced images are cut as by actool") {
  const std::string insets =
      "\"cap-insets\":{\"left\":11,\"right\":9,\"top\":10,\"bottom\":7}";
  makeGroup("A.xcassets");
  imageSet("Nine",
           {at("1x", "a.png",
               "\"resizing\":{\"mode\":\"9-part\",\"center\":{\"mode\":"
               "\"stretch\",\"width\":4,\"height\":3}," + insets + "}")});
  file("Nine", "a.png", grid(40, 30));
  CHECK_EQ(compile().status, 0);
  CHECK_CONTAINS(allRenditions(),
                 "24x20 flags=16 slices=9,"
                 "0,10,11,10,11,10,4,10,15,10,9,10,"
                 "0,7,11,3,11,7,4,3,15,7,9,3,"
                 "0,0,11,7,11,0,4,7,15,0,9,7 turned=1 pixels=0,0 39,29\n");

  // Without a size the center is 1.
  imageSet("Nine", {at("1x", "a.png",
                       "\"resizing\":{\"mode\":\"3-part-horizontal\"," +
                           insets + "}")});
  harness::Result result = compile();
  CHECK_EQ(result.status, 0);
  CHECK_CONTAINS(allRenditions(), "21x30 flags=16 slices=3,0,0,11,30,11,0,1,30,"
                                  "12,0,9,30 turned=1 pixels=0,0 39,29\n");
  CHECK_NOT_CONTAINS(result.out, "too small for the center");

  imageSet("Nine", {at("1x", "a.png",
                       "\"resizing\":{\"mode\":\"9-part\",\"center\":{"
                       "\"width\":30,\"height\":20}," + insets + "}")});
  result = compile();
  CHECK_EQ(result.status, 0);
  CHECK_CONTAINS(result.out, "too small for the center of the resizing");
}

TEST("JPEG images are stored as they are, with their orientation") {
  makeGroup("A.xcassets");
  imageSet("J", {at("1x", "a.jpg")});
  file("J", "a.jpg", turnedJpeg(6));
  CHECK_EQ(compile().status, 0);
  CHECK_CONTAINS(allRenditions(), "JPEG 0x0 flags=16 slices=1,0,0,8,8 ");
  CHECK_CONTAINS(allRenditions(), "turned=6\n");
}

TEST("a template intent is stored") {
  makeGroup("A.xcassets");
  write("A.xcassets/T.imageset/Contents.json",
        "{" + harness::Info + ",\"properties\":{\"template-rendering-intent\":"
        "\"template\"},\"images\":[" + at("1x", "a.png") + "]}");
  file("T", "a.png", grid(2, 2));
  CHECK_EQ(compile().status, 0);
  // The intent is bits 3 and 4 of the flags.
  CHECK_CONTAINS(allRenditions(), "2x2 flags=8 ");
}

TEST("a Display P3 image gets a copy in sRGB, Catalyst only that") {
  makeGroup("A.xcassets");
  imageSet("P", {at("1x", "a.png", "\"display-gamut\":\"display-P3\"")});
  file("P", "a.png", displayP3());
  CHECK_EQ(compile().status, 0);
  CHECK_EQ(describe("P"), "scale=1 : a.png\nscale=1 gamut=1 : a.png\n");
  CHECK_CONTAINS(allRenditions(), "pixels=200,0 200,0\n");
  CHECK_CONTAINS(allRenditions(), "pixels=219,0 219,0\n");

  CHECK_EQ(compileFor("macosx", "14.0", {"--ui-framework-family", "uikit"})
               .status,
           0);
  CHECK_EQ(describe("P"), "scale=1 : a.png\n");
  CHECK_CONTAINS(allRenditions(), "pixels=219,0 219,0\n");
}

TEST("the \"Any\" scale next to others and a subtype at another scale") {
  makeGroup("A.xcassets");
  imageSet("Any", {entry("\"filename\":\"a.png\""), at("1x", "a.png")});
  file("Any", "a.png", grid(2, 2));
  CHECK_CONTAINS(compile().out, "and the \"Any\" scale.");

  imageSet("Any", {at("1x", "a.png")});
  imageSet("S", {"{\"idiom\":\"iphone\",\"subtype\":\"736h\",\"scale\":\"2x\","
                 "\"filename\":\"a.png\"}",
                 "{\"idiom\":\"iphone\",\"subtype\":\"736h\",\"scale\":\"3x\","
                 "\"filename\":\"a.png\"}"});
  file("S", "a.png", grid(2, 2));
  CHECK_EQ(compileFor("iphoneos", "15.0").status, 0);
  CHECK_EQ(describe("S"), "scale=3 idiom=1 subtype=570 : a.png\n");
}

TEST("an entry without a direction is the image before 10.12") {
  const std::string right = "\"language-direction\":\"right-to-left\"";
  makeGroup("A.xcassets");
  imageSet("U", {at("1x", "u.png"),
                 "{\"idiom\":\"mac\",\"scale\":\"1x\",\"filename\":\"m.png\"," +
                     right + "}"});
  imageSet("M", {at("1x", "u.png", right), "{\"idiom\":\"mac\",\"scale\":"
                                           "\"1x\",\"filename\":\"m.png\"}"});
  // The sRGB copy of an image for Display P3 is such an image, too.
  imageSet("P", {at("1x", "u.png", "\"language-direction\":\"left-to-right\""),
                 at("1x", "m.png", "\"display-gamut\":\"display-P3\"")});
  for (const char *set : {"U", "M", "P"}) {
    file(set, "u.png", grid(2, 2));
    file(set, "m.png", grid(3, 3));
  }

  for (const char *target : {"10.11", "10.13"}) {
    CHECK_EQ(compileFor("macosx", target).status, 0);
    CHECK_EQ(describe("U"), "scale=1 : u.png\nscale=1 direction=4 : m.png\n");
    CHECK_EQ(describe("M"), "scale=1 : m.png\nscale=1 direction=4 : u.png\n");
    CHECK_EQ(describe("P"), "scale=1 : m.png\nscale=1 direction=5 : u.png\n"
                            "scale=1 gamut=1 : m.png\n");
  }
}

TEST("JPEG images are files next to Assets.car before 10.10") {
  const std::string right = "\"language-direction\":\"right-to-left\"";
  makeGroup("A.xcassets");
  imageSet("M", {at("1x", "a.jpg"), at("2x", "b.jpg")});
  file("M", "a.jpg", jpeg());
  file("M", "b.jpg", turnedJpeg(3));
  // The copies for sRGB and without a direction are the same file.
  imageSet("P", {at("1x", "a.jpg", "\"display-gamut\":\"display-P3\"")});
  file("P", "a.jpg", jpeg());
  imageSet("R", {at("1x", "a.jpg", right)});
  file("R", "a.jpg", jpeg());

  CHECK_EQ(compileFor("macosx", "10.9").status, 0);
  CHECK_EQ(read("out/M.jpg"), jpeg());
  CHECK_EQ(read("out/M@2x.jpg"), turnedJpeg(3));
  CHECK_EQ(read("out/P.jpg"), jpeg());
  CHECK_EQ(read("out/R.jpg"), jpeg());

  // A run that fails removes all of them, also the one of the file that is
  // damaged now.
  file("M", "a.jpg", "damaged");
  CHECK_EQ(compileFor("macosx", "10.9").status, 1);
  for (const char *name : {"M.jpg", "M@2x.jpg", "P.jpg", "R.jpg"})
    CHECK(!ut::pathExists(path(std::string("out/") + name)));
}

TEST("two images for one file name: the plain one is written") {
  makeGroup("A.xcassets");
  imageSet("P", {at("1x", "d.jpg",
                    "\"appearances\":[{\"appearance\":\"luminosity\","
                    "\"value\":\"dark\"}]"),
                 at("1x", "p.jpg")});
  file("P", "p.jpg", jpeg());
  file("P", "d.jpg", turnedJpeg(3));
  harness::Result result = compileFor("macosx", "10.9");
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.out, "The file \"d.jpg\" of \"P\" cannot be written "
                             "next to Assets.car as \"P.jpg\", which has the "
                             "file \"p.jpg\".");
  CHECK_EQ(compileFor("macosx", "10.9", {"--skip-unsupported"}).status, 0);
  CHECK_EQ(read("out/P.jpg"), jpeg());

  // A file of a set is compared with the other outputs before anything is
  // written.
  result = compileFor("macosx", "10.9",
                      {"--skip-unsupported", "--output-partial-info-plist",
                       path("out/P.jpg")});
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.out, "Two outputs are the file");
}

TEST("data with a direction is one file before 10.11") {
  makeGroup("A.xcassets");
  harness::makeSet("A.xcassets/D.dataset", "data",
                   {entry("\"filename\":\"d.bin\","
                          "\"language-direction\":\"left-to-right\"")});
  write("A.xcassets/D.dataset/d.bin", "x");
  CHECK_EQ(compileFor("macosx", "10.10").status, 0);
  CHECK_EQ(read("out/D.bin"), "x");
}

TEST("outputs that are hard links of each other are replaced") {
  makeGroup("A.xcassets");
  imageSet("I", {at("1x", "a.png")});
  file("I", "a.png", grid(2, 2));
  CHECK_EQ(compile().status, 0);
  REQUIRE(::link(path("out/Assets.car").c_str(),
                 path("out/p.plist").c_str()) == 0);
  CHECK_EQ(compile({"--output-partial-info-plist", path("out/p.plist"),
                    "--product-type", "com.apple.product-type.application"})
               .status,
           0);
  CHECK_CONTAINS(read("out/p.plist"), "<plist");
  CHECK_CONTAINS(harness::dump("out/Assets.car"), "renditions=1 ");
}

namespace {

// The signature and IHDR of a PNG of 'width' x 'height', and no pixels.
std::string header(uint32_t width, uint32_t height) {
  std::string png("\x89PNG\r\n\x1a\n\0\0\0\x0dIHDR", 16);
  for (const uint32_t value : {width, height})
    for (int shift = 24; shift >= 0; shift -= 8)
      png += static_cast<char>(value >> shift);
  return png + std::string("\x08\x06\0\0\0\0\0\0\0", 9);
}

void headerSet(const std::string &name, uint32_t width, uint32_t height) {
  imageSet(name, {at("1x", name + ".png")});
  file(name, name + ".png", header(width, height));
}

} // unnamed namespace

TEST("actool: the pixels of one run are limited") {
  makeGroup("A.xcassets");
  // Together exactly 512 * 2^20 pixels. The files have no pixels, so none
  // are decoded.
  for (int i = 0; i < 8; ++i)
    headerSet("a" + std::to_string(i), 8000, 8000);
  headerSet("b", 8192, 3036);

  harness::Result result = compile({"--skip-unsupported"});
  CHECK_NOT_CONTAINS(result.out, "the limit of one run");

  headerSet("c", 1, 1);
  headerSet("d", 1, 1);
  result = compile({"--skip-unsupported"});
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.out,
                 "The file \"c.png\" of \"c\" has 1x1 pixels. With it the "
                 "images are over 536870912 pixels, the limit of one run.");
  CHECK_EQ(harness::count(result.out, "the limit of one run"), size_t(1));
}
