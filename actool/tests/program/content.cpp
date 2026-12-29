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

#include <cstdio>
#include <string>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

#include "harness/catalog.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

// What is stored for the entries of the sets. The values and the selection are
// those of actool of Xcode 27.3.

using harness::color;
using harness::compile;
using harness::compileFor;
using harness::describe;
using harness::entry;
using harness::makeGroup;
using harness::makeSet;
using harness::path;
using harness::read;
using harness::write;

namespace {

const char SmallPng[] =
    "\x89\x50\x4e\x47\x0d\x0a\x1a\x0a\x00\x00\x00\x0d\x49\x48\x44\x52"
    "\x00\x00\x00\x06\x00\x00\x00\x04\x08\x06\x00\x00\x00\xad\x04\x4e"
    "\x43\x00\x00\x00\x12\x49\x44\x41\x54\x78\xda\x63\x38\xc1\x25\xf2"
    "\x1f\x1b\x66\xa0\x9e\x04\x00\xda\x18\x2d\x79\x8a\x9f\x0d\xef\x00"
    "\x00\x00\x00\x49\x45\x4e\x44\xae\x42\x60\x82";
const char LargePng[] =
    "\x89\x50\x4e\x47\x0d\x0a\x1a\x0a\x00\x00\x00\x0d\x49\x48\x44\x52"
    "\x00\x00\x00\x0c\x00\x00\x00\x08\x08\x06\x00\x00\x00\xcd\xe4\x1e"
    "\xf1\x00\x00\x00\x14\x49\x44\x41\x54\x78\xda\x63\xe0\x3a\x21\xf2"
    "\x9f\x14\xcc\x30\xaa\x81\x16\x1a\x00\xe1\x0e\xb5\xe1\xad\x54\x65"
    "\x6a\x00\x00\x00\x00\x49\x45\x4e\x44\xae\x42\x60\x82";

std::string colors(const std::string &name, const std::vector<std::string> &e) {
  makeSet("A.xcassets/" + name + ".colorset", "colors", e);
  return name;
}

// A color with these components in 'space', if it is not empty.
std::string components(const std::string &values,
                       const std::string &space = "srgb") {
  return "\"color\":{" +
         (space.empty() ? std::string()
                        : "\"color-space\":\"" + space + "\",") +
         "\"components\":{" + values + "}}";
}

std::string rgb(const std::string &red,
                const std::string &alpha = "\"1.000\"") {
  return "\"red\":" + red +
         ",\"green\":\"0.5\",\"blue\":\"0x80\",\"alpha\":" + alpha;
}

// The color of the tests of the selection: red is 'n' / 255.
std::string shade(int n, const std::string &values = "") {
  return (values.empty() ? "" : values + ",") + color(std::to_string(n));
}

std::string stored(int n) {
  char red[32];
  std::snprintf(red, sizeof(red), "%.9g", n / 255.0);
  return std::string(": 1 ") + red + " 0.5 0.501960784 1\n";
}

std::string idiom(const std::string &name, int n,
                  const std::string &values = "") {
  return "{\"idiom\":\"" + name + "\"," + shade(n, values) + "}";
}

std::string reference(const std::string &platform, const std::string &name) {
  return "\"color\":{\"platform\":\"" + platform + "\",\"reference\":\"" +
         name + "\"}";
}

void imageSet(const std::string &name, const std::string &entries) {
  write("A.xcassets/" + name + ".imageset/Contents.json",
        "{" + harness::Info + ",\"images\":[" + entries + "]}");
  write("A.xcassets/" + name + ".imageset/a.png",
        std::string(SmallPng, sizeof(SmallPng) - 1));
  write("A.xcassets/" + name + ".imageset/b.png",
        std::string(LargePng, sizeof(LargePng) - 1));
}

const char *const Catalyst[] = {"--ui-framework-family", "uikit"};

harness::Result compileCatalyst() {
  return compileFor("macosx", "14.0", {Catalyst[0], Catalyst[1]});
}

} // unnamed namespace

TEST("components are stored with the values of actool") {
  makeGroup("A.xcassets");
  const struct {
    const char *name;
    const char *red;
    const char *expected;
  } cases[] = {{"Integer", "\"1\"", "0.00392156863"},
               {"Hex", "\"0x1\"", "0.0666666667"},
               {"Decimal", "\"0.8\"", "0.800000012"},
               {"Number", "255", "255"},
               {"Exponent", "\"5e-1\"", "0.0196078431"},
               {"Percent", "\"50%\"", "0.196078431"},
               {"Suffix", "\"0.5abc\"", "0.5"},
               {"Cut", "\"1.5e\"", "1.5"},
               {"HexPoint", "\"0x1.8\"", "0"},
               {"Large", "\"300\"", "1.17647059"}};
  for (const auto &test : cases)
    colors(test.name, {entry(components(rgb(test.red)))});
  colors("Above", {entry(components(rgb("\"0\"", "\"300\"")))});
  colors("Below", {entry(components(rgb("\"0\"", "\"-0.5\"")))});
  colors("Gray", {entry(components("\"white\":\"0.25\",\"red\":\"0.75\","
                                   "\"alpha\":\"1.0\"",
                                   "gray-gamma-22"))});
  colors("Default", {entry(components(rgb("\"1.0\""), ""))});
  // Stored as gamma 2.2 gray, with the numbers as they are.
  colors("Linear", {entry(components("\"white\":\"1.5\",\"alpha\":\"1.0\"",
                                     "extended-linear-gray"))});

  const harness::Result result = compile();
  CHECK_EQ(result.status, 0);
  for (const auto &test : cases)
    CHECK_EQ(describe(test.name), std::string("scale=1 : 1 ") + test.expected +
                                      " 0.5 0.501960784 1\n");
  CHECK_EQ(describe("Above"), "scale=1 : 1 0 0.5 0.501960784 1\n");
  CHECK_EQ(describe("Below"), "scale=1 : 1 0 0.5 0.501960784 0\n");
  CHECK_EQ(describe("Gray"), "scale=1 : 2 0.25 1\n");
  CHECK_EQ(describe("Default"), "scale=1 : 3 1 0.5 0.501960784 1\n");
  CHECK_EQ(describe("Linear"), "scale=1 : 2 1.5 1\n");
  CHECK_CONTAINS(result.out, "\"Default\" has no color space");
  CHECK_CONTAINS(result.out, "has an alpha outside of 0 to 1");
}

TEST("system colors have the value of the platform that is built") {
  makeGroup("A.xcassets");
  colors("Label", {entry(reference("ios", "labelColor"))});
  colors("Link", {entry(reference("ios", "linkColor"))});
  colors("Unknown", {entry(reference("osx", "redColor"))});

  CHECK_EQ(compile().status, 0);
  CHECK_EQ(describe("Label"), "scale=1 : 1 0 0 0 0.847058824\n");
  CHECK_EQ(describe("Unknown"), "scale=1 : 1 0.567 0.464 1 1\n");

  CHECK_EQ(compileFor("iphoneos", "15.0").status, 0);
  CHECK_EQ(describe("Label"), "scale=1 : 2 0 1\n");
  CHECK_EQ(describe("Link"), "scale=1 : 4 0 0.477999985 1 1\n");
}

TEST("a system color has the value of the entry's appearance") {
  const std::string dark =
      "\"appearances\":[{\"appearance\":\"luminosity\",\"value\":\"dark\"}],";
  makeGroup("A.xcassets");
  colors("Label", {entry(reference("ios", "labelColor")),
                   entry(dark + reference("ios", "labelColor"))});
  // The tinted appearance is one of icons only.
  colors("Tinted",
         {entry(shade(1)),
          entry(shade(2, "\"appearances\":[{\"appearance\":\"luminosity\","
                         "\"value\":\"tinted\"}]"))});

  const harness::Result result = compileFor("iphoneos", "15.0");
  CHECK_EQ(result.status, 0);
  CHECK_EQ(describe("Label"),
           "scale=1 : 2 0 1\nscale=1 appearance=1 : 2 1 1\n");
  CHECK_EQ(describe("Tinted"), "scale=1 " + stored(1));
  CHECK_CONTAINS(result.out, "\"Tinted\" has an unassigned child.");
}

TEST("a system color in high contrast light has its own value") {
  const std::string lightHigh =
      "\"appearances\":[{\"appearance\":\"luminosity\",\"value\":\"light\"},"
      "{\"appearance\":\"contrast\",\"value\":\"high\"}],";
  makeGroup("A.xcassets");
  colors("Blue",
         {entry(lightHigh + reference("ios", "systemBlueColor"))});
  colors("Label", {entry(lightHigh + reference("ios", "labelColor"))});

  CHECK_EQ(compile().status, 0);
  CHECK_EQ(describe("Blue"), "scale=1 appearance=9 : 1 0.117647059 "
                             "0.431372549 0.956862745 1\n");

  // On iOS, most take the value of dark with high contrast.
  CHECK_EQ(compileFor("iphoneos", "15.0").status, 0);
  CHECK_EQ(describe("Blue"),
           "scale=1 appearance=5 : 1 0.361000001 0.722000003 1 1\n");
  CHECK_EQ(describe("Label"), "scale=1 appearance=5 : 2 1 1\n");
}

TEST("macOS selects the mac entry and no classes") {
  makeGroup("A.xcassets");
  // The universal entries give way, with their conflict.
  colors("Mac", {entry(shade(1)),
                 entry(shade(4, "\"display-gamut\":\"sRGB\"")),
                 idiom("mac", 2),
                 idiom("iphone", 3)});
  colors("Classes", {entry(shade(1)), entry(shade(2, "\"memory\":\"2GB\""))});
  colors("Direction",
         {entry(shade(1)),
          entry(shade(2, "\"language-direction\":\"right-to-left\""))});
  colors("Gamut", {entry(shade(2, "\"display-gamut\":\"sRGB\"")),
                   entry(shade(1))});

  const harness::Result result = compile();
  CHECK_EQ(result.status, 0);
  CHECK_EQ(describe("Mac"), "scale=1 " + stored(2));
  CHECK_EQ(describe("Classes"), "scale=1 " + stored(1));
  CHECK_EQ(describe("Direction"), "scale=1 " + stored(1));
  CHECK_EQ(describe("Gamut"), "scale=1 " + stored(1));
  CHECK_CONTAINS(result.out, "\"Classes\" has entries for classes");
  CHECK_NOT_CONTAINS(result.out, "\"Mac\" has");
  CHECK_CONTAINS(result.out, "\"Direction\" has an unassigned child");
  CHECK_CONTAINS(result.out,
                 "\"Gamut\" has entries that differ only in the gamut");

}

TEST("appearances have the numbers of the platform") {
  const std::string both =
      "\"appearances\":[{\"appearance\":\"luminosity\",\"value\":\"dark\"},"
      "{\"appearance\":\"contrast\",\"value\":\"high\"}]";
  makeGroup("A.xcassets");
  colors("Dark", {entry(shade(1)), entry(shade(2, both))});
  // An appearance without a value gives way to an entry without one.
  colors("Weak", {entry(shade(1, "\"appearances\":[{\"appearance\":"
                                 "\"luminosity\"}]")),
                  entry(shade(2))});
  colors("Twice",
         {entry(shade(1, "\"appearances\":[{\"appearance\":\"luminosity\","
                         "\"value\":\"light\"},{\"appearance\":"
                         "\"luminosity\",\"value\":\"dark\"}]"))});
  const std::string lightHigh =
      "\"appearances\":[{\"appearance\":\"luminosity\",\"value\":\"light\"},"
      "{\"appearance\":\"contrast\",\"value\":\"high\"}]";
  colors("Light", {entry(shade(1)), entry(shade(2, lightHigh))});

  const harness::Result result = compile();
  CHECK_EQ(result.status, 0);
  CHECK_EQ(describe("Dark"),
           "scale=1 " + stored(1) + "scale=1 appearance=6 " + stored(2));
  CHECK_EQ(describe("Weak"), "scale=1 " + stored(2));
  CHECK_CONTAINS(result.out, "has more than one luminosity");
  CHECK_EQ(describe("Light"),
           "scale=1 " + stored(1) + "scale=1 appearance=9 " + stored(2));

  CHECK_EQ(compileFor("iphoneos", "15.0").status, 0);
  CHECK_EQ(describe("Dark"),
           "scale=1 " + stored(1) + "scale=1 appearance=3 " + stored(2));
  CHECK_EQ(describe("Light"),
           "scale=1 " + stored(1) + "scale=1 appearance=5 " + stored(2));
}

TEST("the language direction of colors and data is dropped") {
  makeGroup("A.xcassets");
  const std::string right = "\"language-direction\":\"right-to-left\"";
  // The first entry is used.
  colors("First", {entry(shade(1, right)), entry(shade(2))});
  colors("Alone", {entry(shade(3, right))});
  CHECK_EQ(compile().status, 0);
  CHECK_EQ(describe("First"), "scale=1 " + stored(1));
  CHECK_EQ(describe("Alone"), "scale=1 " + stored(3));
}

TEST("iOS keeps every memory class") {
  makeGroup("A.xcassets");
  colors("Memory", {entry(shade(1)), entry(shade(2, "\"memory\":\"1GB\"")),
                    entry(shade(3, "\"memory\":\"4GB\""))});
  CHECK_EQ(compileFor("iphoneos", "15.0").status, 0);
  CHECK_EQ(describe("Memory"), "scale=1 " + stored(1) + "scale=1 memory=1 " +
                                   stored(2) + "scale=1 memory=3 " +
                                   stored(3));
}

TEST("Mac Catalyst selects as actool") {
  makeGroup("A.xcassets");
  colors("Memory", {entry(shade(1)), entry(shade(2, "\"memory\":\"1GB\"")),
                    entry(shade(3, "\"memory\":\"4GB\""))});
  colors("Graphics",
         {entry(shade(1)),
          entry(shade(2, "\"graphics-feature-set\":\"metal2v2\""))});
  colors("Pad", {entry(shade(1)), idiom("ipad", 2)});
  colors("Variant",
         {idiom("ipad", 1), idiom("ipad", 2, "\"subtype\":\"mac-catalyst\""),
          idiom("mac", 3)});
  colors("Sized", {entry(shade(1, "\"width-class\":\"regular\""))});
  colors("Gamut", {entry(shade(1, "\"display-gamut\":\"display-P3\""))});

  const harness::Result result = compileCatalyst();
  CHECK_EQ(result.status, 0);
  // The highest memory class replaces the plain entry, too.
  CHECK_EQ(describe("Memory"), "scale=1 memory=3 " + stored(3));
  CHECK_EQ(describe("Graphics"), "scale=1 " + stored(1));
  // Universal gives way to the iPad entry, which the Mac uses, too.
  CHECK_EQ(describe("Pad"), "scale=1 idiom=2 " + stored(2));
  CHECK_EQ(describe("Variant"), "scale=1 idiom=2 subtype=32401 " + stored(2) +
                                    "scale=1 idiom=7 " + stored(3));
  CHECK_EQ(describe("Sized"), "");
  CHECK_EQ(describe("Gamut"), "scale=1 " + stored(1));
  CHECK_CONTAINS(result.out, "\"Graphics\" has entries for classes");
  CHECK_CONTAINS(result.out, "\"Sized\" has entries for classes");
}

TEST("a device that does not fit the platform is an error") {
  makeGroup("A.xcassets");
  colors("C", {entry(shade(1))});
  harness::Result result =
      compileFor("iphoneos", "15.0", {"--target-device", "mac"});
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.out, "No target device fits the platform");

  result = compileFor("macosx", "14.0",
                      {Catalyst[0], Catalyst[1], "--target-device", "iphone"});
  CHECK_EQ(result.status, 1);

  result = compileFor("macosx", "14.0", {"--target-device", "iphone"});
  CHECK_EQ(result.status, 0);
  CHECK_EQ(describe("C"), "scale=1 " + stored(1));
}

TEST("entries with a locale are stored for that locale") {
  makeGroup("A.xcassets");
  colors("Locale", {entry(shade(1)), entry(shade(2, "\"locale\":\"de\"")),
                    entry(shade(3, "\"locale\":\"fr\""))});
  colors("Only", {entry(shade(4, "\"locale\":\"de\""))});
  // Of two entries for one locale the first counts.
  colors("Twice", {entry(shade(5, "\"locale\":\"de\"")),
                   entry(shade(6, "\"locale\":\"de\""))});
  // "localizable" alone changes nothing.
  write("A.xcassets/Localizable.colorset/Contents.json",
        "{" + harness::Info + ",\"properties\":{\"localizable\":true},"
        "\"colors\":[" + entry(shade(7)) + "]}");

  const harness::Result result =
      compile({"--output-partial-info-plist", path("out/partial.plist")});
  CHECK_EQ(result.status, 0);
  CHECK_CONTAINS(result.out, "\"Twice\" has an unassigned child.");
  // The numbers are the hashes of "de" and "fr".
  CHECK_EQ(describe("Locale"),
           "scale=1 " + stored(1) + "scale=1 locale=25626 " + stored(3) +
               "scale=1 locale=4651 " + stored(2));
  CHECK_EQ(describe("Only"), "scale=1 locale=4651 " + stored(4));
  CHECK_EQ(describe("Twice"), "scale=1 locale=4651 " + stored(5));
  CHECK_EQ(describe("Localizable"), "scale=1 " + stored(7));

  const std::string partial = read("out/partial.plist");
  CHECK_CONTAINS(partial, "CFBundleLocalizations");
  CHECK_CONTAINS(partial, "<string>de</string>");
  CHECK_CONTAINS(partial, "<string>fr</string>");

  CHECK_EQ(compile({"--output-partial-info-plist", path("out/partial.plist"),
                    "--include-partial-info-plist-localizations", "NO"})
               .status,
           0);
  CHECK_NOT_CONTAINS(read("out/partial.plist"), "CFBundleLocalizations");
}

TEST("an image for a locale, and a data set whose locale is ignored") {
  makeGroup("A.xcassets");
  imageSet("I", entry("\"scale\":\"1x\",\"filename\":\"a.png\"") + "," +
                    entry("\"scale\":\"1x\",\"filename\":\"b.png\","
                          "\"locale\":\"de\""));
  harness::makeSet("A.xcassets/D.dataset", "data",
                   {entry("\"filename\":\"a\",\"locale\":\"de\""),
                    entry("\"filename\":\"b\"")});
  write("A.xcassets/D.dataset/a", "first");
  write("A.xcassets/D.dataset/b", "second");

  const harness::Result result =
      compile({"--output-partial-info-plist", path("out/partial.plist")});
  CHECK_EQ(result.status, 0);
  CHECK_EQ(describe("I"), "scale=1 : a.png\nscale=1 locale=4651 : b.png\n");
  CHECK_CONTAINS(result.out, "The data set \"D\" has an unassigned child.");
  CHECK_NOT_CONTAINS(describe("D"), "locale=");
}

TEST("images are stored with their scales and intent") {
  makeGroup("A.xcassets");
  imageSet("I", entry("\"scale\":\"1x\",\"filename\":\"a.png\"") + "," +
                 entry("\"scale\":\"2x\",\"filename\":\"b.png\""));
  // An entry with an unknown scale is left out.
  imageSet("Odd", entry("\"scale\":\"1x\",\"filename\":\"a.png\"") + "," +
                   entry("\"scale\":\"4x\",\"filename\":\"b.png\""));
  imageSet("Empty", entry("\"scale\":\"1x\",\"filename\":\"a.png\"") + "," +
                     entry("\"scale\":\"1x\""));

  const harness::Result result = compile();
  CHECK_EQ(result.status, 0);
  CHECK_EQ(describe("I"), "scale=1 : a.png\nscale=2 : b.png\n");
  CHECK_EQ(describe("Odd"), "scale=1 : a.png\n");
  CHECK_EQ(describe("Empty"), "");
  CHECK_NOT_CONTAINS(result.out, "\"Any\" scale");
}

TEST("macOS before 10.12 has an image without a direction, too") {
  makeGroup("A.xcassets");
  imageSet("I", entry("\"scale\":\"1x\",\"filename\":\"a.png\","
                      "\"language-direction\":\"left-to-right\""));
  CHECK_EQ(compileFor("macosx", "10.11").status, 0);
  CHECK_EQ(describe("I"), "scale=1 : a.png\nscale=1 direction=5 : a.png\n");
  CHECK_EQ(harness::count(harness::dump("out/Assets.car"), "flags=0x50"), 2u);
  CHECK_EQ(compileFor("macosx", "10.12").status, 0);
  CHECK_EQ(describe("I"), "scale=1 direction=5 : a.png\n");
}

TEST("sets of one name are refused in composed and decomposed form") {
  makeGroup("A.xcassets");
  colors("\xc3\xa9", {entry(shade(1))});
  if (ut::pathExists(path("A.xcassets/e\xcc\x81.colorset")))
    SKIP("the file system takes both forms of a name for one");
  colors("e\xcc\x81", {entry(shade(2))});
  const harness::Result result = compile();
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.out, "in composed and in decomposed Unicode form.");
}

TEST("data takes its type from the file name") {
  makeGroup("A.xcassets");
  makeSet("A.xcassets/D.dataset", "data",
          {entry("\"filename\":\"d.JSON\"")});
  write("A.xcassets/D.dataset/d.JSON", "{}");
  CHECK_EQ(compile().status, 0);
  CHECK_CONTAINS(harness::dump("out/Assets.car"), " public.json\n");
}

TEST("macOS before 10.11 gets data as files next to Assets.car") {
  makeGroup("A.xcassets");
  makeSet("A.xcassets/D.dataset", "data",
          {entry("\"filename\":\"other.tar.gz\"")});
  write("A.xcassets/D.dataset/other.tar.gz", "x");
  makeSet("A.xcassets/E.dataset", "data", {entry("\"filename\":\"plain\"")});
  write("A.xcassets/E.dataset/plain", "y");
  CHECK_EQ(compileFor("macosx", "10.10").status, 0);
  CHECK_EQ(harness::read("out/D.gz"), "x");
  CHECK_EQ(harness::read("out/E."), "y");
  CHECK(!ut::pathExists(path("out/Assets.car")));
  CHECK_EQ(compileFor("macosx", "10.11").status, 0);
  CHECK_CONTAINS(harness::dump("out/Assets.car"), "renditions=2 ");
}

TEST("a damaged image and a read-only output directory leave no output") {
  makeGroup("A.xcassets");
  imageSet("I", entry("\"scale\":\"1x\",\"filename\":\"a.png\""));
  write("A.xcassets/I.imageset/a.png",
        std::string(SmallPng, sizeof(SmallPng) - 20));
  harness::Result result = compile();
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.out, "\"a.png\" of the image set \"I\" cannot be read");
  CHECK(!ut::pathExists(path("out/Assets.car")));

  imageSet("I", entry("\"scale\":\"1x\",\"filename\":\"a.png\""));
  REQUIRE(ut::makeDirs(path("locked")));
  REQUIRE(::chmod(path("locked").c_str(), 0500) == 0);
  // root writes there, too.
  if (::geteuid() != 0) {
    result = compile({}, "A.xcassets", "locked");
    CHECK_EQ(result.status, 1);
    CHECK_CONTAINS(result.out, "Cannot write");
    CHECK(!ut::pathExists(path("locked/Assets.car")));
  }
  REQUIRE(::chmod(path("locked").c_str(), 0700) == 0);
}
