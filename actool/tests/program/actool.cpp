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

#include "common/base/util/bytes.h"
#include "harness/catalog.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

// The messages and their sections are those of actool of Xcode 27.3. The
// catalogs that it writes are checked with the reader of common/.

using harness::arguments;
using harness::color;
using harness::compile;
using harness::count;
using harness::dump;
using harness::entry;
using harness::makeGroup;
using harness::makeSet;
using harness::path;
using harness::read;
using harness::write;

namespace {

const char *const Dark =
    "\"appearances\":[{\"appearance\":\"luminosity\",\"value\":\"dark\"}],";

// A catalog with a color and a data set.
void makeCatalog(const std::string &name) {
  makeGroup(name);
  makeSet(name + "/Accent.colorset", "colors",
          {entry(color("1")), entry(Dark + color("0.25"))});
  makeSet(name + "/Blob.dataset", "data",
          {entry("\"filename\":\"blob.json\"")});
  write(name + "/Blob.dataset/blob.json", "{\"a\":1}");
}

} // unnamed namespace

TEST("--version gives the version of Apple's actool that is followed") {
  harness::Result result = harness::runTool({"--version"});
  CHECK_EQ(result.status, 0);
  CHECK_CONTAINS(result.out, "<key>com.apple.actool.version</key>");
  CHECK_CONTAINS(result.out, "<key>bundle-version</key>\n\t\t<string>25509<");
  CHECK_CONTAINS(result.out, "<string>27.3</string>");
  CHECK_CONTAINS(result.out, "<key>osxcross-version</key>");

  result = harness::runTool(
      {"--version", "--output-format", "human-readable-text"});
  CHECK_CONTAINS(result.out, "/* com.apple.actool.version */\n"
                             "bundle-version: 25509\n"
                             "short-bundle-version: 27.3\n");
}

TEST("a wrong command line writes nothing") {
  makeCatalog("A.xcassets");
  harness::Result result = compile({"--bogus"});
  CHECK_EQ(result.status, 1);
  CHECK_EQ(result.out, "/* com.apple.actool.errors */\n"
                       "actool: error: Unknown argument '--bogus'.\n");
  CHECK(!ut::pathExists(path("out/Assets.car")));

  result = harness::runTool({"--compile", path("out")});
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.out, "Not enough arguments provided; where is the "
                             "input document to operate on?");

  result = harness::runTool({path("A.xcassets"), "--compile", path("out")});
  CHECK_CONTAINS(result.out, "requires passing \"--platform");
  CHECK_CONTAINS(result.out, "requires passing \"--minimum-deployment-target");

  result = harness::runTool(arguments(path("A.xcassets"), path("none")));
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.out, "The output directory \"" + path("none") +
                                 "\" does not exist.");
}

TEST("colors and data sets are compiled, with the plist and dependencies") {
  makeCatalog("A.xcassets");
  const harness::Result result = compile(
      {"--accent-color", "Accent", "--output-partial-info-plist",
       path("p.plist"), "--export-dependency-info", path("d.dep")});
  CHECK_EQ(result.status, 0);
  CHECK_EQ(result.out, "/* com.apple.actool.compilation-results */\n" +
                           path("p.plist") + "\n" + path("out/Assets.car") +
                           "\n\n");

  const std::string text = dump("out/Assets.car");
  CHECK_CONTAINS(text, "platform=macosx deployment=11.0 renditions=3");
  CHECK_CONTAINS(text, "'Accent'");
  CHECK_CONTAINS(text, "'Blob'");
  CHECK_CONTAINS(text, "appearance=1 ");

  CHECK_CONTAINS(read("p.plist"), "<key>NSAccentColorName</key>\n\t"
                                  "<string>Accent</string>");

  const std::string dependencies = read("d.dep");
  CHECK_EQ(dependencies.substr(0, 14), std::string("\0actool-25509\0", 14));
  CHECK_CONTAINS(dependencies, "\x10" + path("A.xcassets") + std::string(1, 0));
  CHECK_CONTAINS(dependencies,
                 "\x10" + path("A.xcassets/Blob.dataset/blob.json"));
  CHECK_CONTAINS(dependencies, "\x40" + path("out/Assets.car"));
  CHECK_EQ(count(dependencies, "\x10" + path("A.xcassets") + '\0'), 1u);
}

TEST("a missing accent color is a notice, and the plist is empty") {
  makeCatalog("A.xcassets");
  const harness::Result result = compile(
      {"--accent-color", "Nope", "--output-partial-info-plist",
       path("p.plist")});
  CHECK_EQ(result.status, 0);
  CHECK_CONTAINS(result.out, "warning: Accent color \xe2\x80\x98Nope"
                             "\xe2\x80\x99 is not present in any asset "
                             "catalogs.");
  CHECK_CONTAINS(read("p.plist"), "<dict/>");
}

// The AccentColor of a new project has one entry without a color.
TEST("a color set without a color for the platform gets no message") {
  const std::string entries[] = {"{\"idiom\":\"universal\"}",
                                 "{\"idiom\":\"ipad\"," + color("1") + "}"};

  for (const std::string &set : entries) {
    ut::Context context(set);
    makeSet("A.xcassets/Accent.colorset", "colors", {set});
    makeGroup("A.xcassets");
    const harness::Result result =
        compile({"--accent-color", "Accent", "--output-partial-info-plist",
                 path("p.plist")});
    CHECK_EQ(result.status, 0);
    CHECK_NOT_CONTAINS(result.out, "warning:");
    CHECK_CONTAINS(read("p.plist"), "<dict/>");
  }
}

TEST("the output depends on the content of the catalogs only") {
  makeCatalog("A.xcassets");
  CHECK_EQ(compile().status, 0);
  // The same files in another folder, written in the opposite order.
  write("other/B.xcassets/Blob.dataset/blob.json", "{\"a\":1}");
  makeSet("other/B.xcassets/Blob.dataset", "data",
          {entry("\"filename\":\"blob.json\"")});
  makeSet("other/B.xcassets/Accent.colorset", "colors",
          {entry(Dark + color("0.25")), entry(color("1"))});
  makeGroup("other/B.xcassets");
  CHECK_EQ(compile({}, "other/B.xcassets", "out2").status, 0);
  CHECK(read("out/Assets.car") == read("out2/Assets.car"));
}

TEST("after an error no output is left, an old one neither") {
  makeCatalog("A.xcassets");
  const std::vector<std::string> extra = {
      "--output-partial-info-plist", path("p.plist"),
      "--export-dependency-info", path("d.dep")};
  CHECK_EQ(compile(extra).status, 0);

  write("A.xcassets/Accent.colorset/Contents.json", "{");
  const harness::Result result = compile(extra);
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.out, "The Contents.json describing the "
                             "\"Accent.colorset\" is not valid JSON.");
  CHECK_CONTAINS(result.out,
                 "/* com.apple.actool.compilation-results */\n\n");
  CHECK(!ut::pathExists(path("out/Assets.car")));
  CHECK(!ut::pathExists(path("p.plist")));
  CHECK(!ut::pathExists(path("d.dep")));
}

TEST("a catalog with nothing for the platform removes an old Assets.car") {
  makeCatalog("A.xcassets");
  CHECK_EQ(compile().status, 0);
  makeGroup("E.xcassets");
  makeSet("E.xcassets/Phone.colorset", "colors",
          {"{\"idiom\":\"iphone\"," + color("1") + "}"});
  const harness::Result result = compile({}, "E.xcassets");
  CHECK_EQ(result.status, 0);
  CHECK_NOT_CONTAINS(result.out, "warning:");
  CHECK(!ut::pathExists(path("out/Assets.car")));
}

TEST("outputs inside of a catalog are refused") {
  makeCatalog("A.xcassets");
  harness::Result result = compile({}, "A.xcassets", "A.xcassets/Blob.dataset");
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.out, "is an input or inside of a catalog.");
  CHECK(!ut::pathExists(path("A.xcassets/Blob.dataset/Assets.car")));

  const std::string blob = path("A.xcassets/Blob.dataset/blob.json");
  result = compile({"--output-partial-info-plist", blob});
  CHECK_EQ(result.status, 1);
  CHECK_EQ(read("A.xcassets/Blob.dataset/blob.json"), "{\"a\":1}");

  REQUIRE(ut::makeSymlink(path("A.xcassets"), path("link")));
  result = compile({"--export-dependency-info", path("link/d.dep")});
  CHECK_EQ(result.status, 1);
  CHECK(!ut::pathExists(path("A.xcassets/d.dep")));
}

TEST("an output that cannot be written leaves no other") {
  makeCatalog("A.xcassets");
  const harness::Result result =
      compile({"--output-partial-info-plist", path("none/p.plist")});
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.out, "Cannot write \"" + path("none/p.plist"));
  CHECK(!ut::pathExists(path("out/Assets.car")));
}

TEST("two outputs that are one file are refused") {
  makeCatalog("A.xcassets");
  REQUIRE(ut::makeDirs(path("out")));
  const std::vector<std::vector<std::string>> cases = {
      {"--export-dependency-info", path("out/./Assets.car")},
      {"--output-partial-info-plist", path("out/Assets.car")},
      {"--output-partial-info-plist", path("x"), "--export-dependency-info",
       path("x")}};
  for (const std::vector<std::string> &extra : cases) {
    const harness::Result result = compile(extra);
    CHECK_EQ(result.status, 1);
    CHECK_CONTAINS(result.out, "Two outputs are the file");
    CHECK(!ut::pathExists(path("out/Assets.car")));
    CHECK(!ut::pathExists(path("x")));
  }
}

TEST("/dev/null is an output") {
  makeCatalog("A.xcassets");
  const harness::Result result =
      compile({"--output-partial-info-plist", "/dev/null",
               "--export-dependency-info", "/dev/null"});
  CHECK_EQ(result.status, 0);
  CHECK(ut::pathExists(path("out/Assets.car")));
}

TEST("an input is not replaced by way of a hard link") {
  makeCatalog("A.xcassets");
  REQUIRE(link(path("A.xcassets/Blob.dataset/blob.json").c_str(),
               path("hard").c_str()) == 0);
  const harness::Result result =
      compile({"--export-dependency-info", path("hard")});
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.out, "is an input or inside of a catalog.");
  CHECK_EQ(read("hard"), "{\"a\":1}");
}

TEST("a wrong command line removes the outputs of an earlier run") {
  makeCatalog("A.xcassets");
  const std::vector<std::string> extra = {
      "--output-partial-info-plist", path("p.plist"),
      "--export-dependency-info", path("d.dep")};
  CHECK_EQ(compile(extra).status, 0);
  std::vector<std::string> wrong = extra;
  wrong.push_back("--bogus");
  CHECK_EQ(compile(wrong).status, 1);
  CHECK(!ut::pathExists(path("out/Assets.car")));
  CHECK(!ut::pathExists(path("p.plist")));
  CHECK(!ut::pathExists(path("d.dep")));
}

TEST("errors in xml1 name their place, and the text is UTF-8") {
  if (!ut::makeDirs(path("B\xff\xc2\x85.xcassets")))
    SKIP("the file system refuses names that are not UTF-8");
  makeCatalog("B\xff\xc2\x85.xcassets");
  write("B\xff\xc2\x85.xcassets/Accent.colorset/Contents.json", "{");
  REQUIRE(ut::makeDirs(path("out")));
  const harness::Result result = harness::runTool(
      {path("B\xff\xc2\x85.xcassets"), "--compile", path("out"), "--platform",
       "macosx", "--minimum-deployment-target", "11.0"});
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.out, "<key>failure-reason</key>");
  CHECK_CONTAINS(result.out, "B??.xcassets</string>");
}

TEST("a link in a catalog is refused") {
  makeCatalog("A.xcassets");
  REQUIRE(ut::makeSymlink(path("A.xcassets/Blob.dataset"),
                          path("A.xcassets/Link.dataset")));
  const harness::Result result = compile({"--skip-unsupported"});
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.out, "is a symbolic link, which is not read.");
}

TEST("the sticker options of Xcode are accepted") {
  makeCatalog("A.xcassets");
  const harness::Result result = compile(
      {"--include-sticker-content", "--stickers-icon-role", "extension"});
  CHECK_EQ(result.status, 0);
}

TEST("unsupported content is an error or, on request, named and left out") {
  makeCatalog("A.xcassets");
  write("A.xcassets/Stars.symbolset/Contents.json", "{}");
  harness::Result result = compile();
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.out, "unsupported type \"symbolset\"");
  CHECK(!ut::pathExists(path("out/Assets.car")));

  result = compile({"--skip-unsupported"});
  CHECK_EQ(result.status, 0);
  CHECK_CONTAINS(result.out, "warning: Left out: ");
  CHECK_CONTAINS(result.out, "actool: warning: 1 item was left out.");
  CHECK_CONTAINS(result.out, "Stars.symbolset");
  CHECK(ut::pathExists(path("out/Assets.car")));
}

TEST("system colors and unusual components give the warnings of actool") {
  makeGroup("A.xcassets");
  const auto reference = [](const std::string &platform,
                            const std::string &name) {
    return "\"color\":{\"platform\":\"" + platform + "\",\"reference\":\"" +
           name + "\"}";
  };
  makeSet("A.xcassets/Label.colorset", "colors",
          {entry(reference("ios", "labelColor"))});
  makeSet("A.xcassets/Link.colorset", "colors",
          {entry(reference("ios", "linkColor"))});
  makeSet("A.xcassets/Red.colorset", "colors",
          {entry(reference("osx", "redColor"))});
  makeSet("A.xcassets/Odd.colorset", "colors",
          {entry(color("50%", "linear-srgb"))});
  const harness::Result result = compile();
  CHECK_EQ(result.status, 0);
  CHECK_CONTAINS(result.out,
                 "Link references a system color named linkColor for platform "
                 "iOS, but the catalog is building for macOS.");
  CHECK_NOT_CONTAINS(result.out, "Label references");
  CHECK_CONTAINS(result.out, "Unable to find macOS system color named: "
                             "redColor, older systems");
  CHECK_CONTAINS(result.out, "has the component \"50%\"");
  CHECK_CONTAINS(result.out, "stored as Display P3");
  dump("out/Assets.car");
}

TEST("iOS keeps the entries of its devices and the classes") {
  makeGroup("A.xcassets");
  makeSet("A.xcassets/C.colorset", "colors",
          {entry(color("1")), "{\"idiom\":\"iphone\"," + color("2") + "}",
           "{\"idiom\":\"ipad\"," + color("3") + "}",
           "{\"idiom\":\"mac\"," + color("4") + "}",
           entry("\"memory\":\"2GB\"," + color("5")),
           entry("\"graphics-feature-set\":\"metal2v2\"," + color("6"))});
  REQUIRE(ut::makeDirs(path("out")));
  const harness::Result result = harness::runTool(
      {path("A.xcassets"), "--compile", path("out"), "--platform", "iphoneos",
       "--minimum-deployment-target", "15.0"});
  CHECK_EQ(result.status, 0);
  const std::string text = dump("out/Assets.car");
  // Universal stays, as CarPlay, an idiom of the phone, has no entry.
  CHECK_CONTAINS(text, "renditions=5 ");
  CHECK_CONTAINS(text, "idiom=1 ");
  CHECK_CONTAINS(text, "idiom=2 ");
  CHECK_CONTAINS(text, "memory=2 ");
  CHECK_CONTAINS(text, "graphics=2 ");
}

TEST("a catalog that does not exist gives a warning, as with Apple's actool") {
  const harness::Result result = harness::compile({}, "Missing.xcassets");
  CHECK_EQ(result.status, 0);
  CHECK_CONTAINS(result.out, "Missing.xcassets: warning: Failed to read file "
                             "attributes");
}
