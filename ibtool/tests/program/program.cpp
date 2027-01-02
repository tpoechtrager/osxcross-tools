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
 *  exception for OpenSSL; see ibtool/COPYING.                         *
 ***********************************************************************/

// Options, messages, products and --link. The texts of the messages are those
// of Apple's ibtool (report/2026-12-30, options/).

#include <map>

#include "common/base/plist/plist.h"
#include "common/base/util/file.h"
#include "common/base/util/text.h"
#include "harness/nib-query.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

using harness::compile;
using harness::readData;
using harness::runTool;

namespace {

const std::vector<std::string> Target = {"--minimum-deployment-target",
                                         "14.0"};

std::string read(const std::string &path) {
  std::string data;
  REQUIRE(ut::readFile(path, data));
  return data;
}

plist::Value readPlist(const std::string &path) {
  plist::Value value;
  REQUIRE(plist::parse(read(path), value));
  return value;
}

} // unnamed namespace

TEST("no arguments") {
  const harness::Result result = runTool({});
  CHECK_EQ(result.status, 0);
  CHECK_EQ(result.out, "");
}

TEST("errors of the run") {
  const std::string human = "human-readable-text";
  CHECK_EQ(runTool({"--output-format", human, "--nonsense"}).out,
           "/* com.apple.ibtool.errors */\n"
           "error: Unknown argument '--nonsense'.\n");
  const harness::Result none = runTool({"--compile", "x.nib"});
  CHECK_EQ(none.status, 1);
  CHECK_CONTAINS(none.out, "<string>Not enough arguments provided; where is "
                           "the input document to operate on?</string>");
  CHECK_NOT_CONTAINS(none.out, "document.errors");
  const harness::Result missing = runTool(
      {"--errors", "--compile", "x.nib", ut::tmpDir() + "/none.xib"});
  CHECK_CONTAINS(missing.out, "could not open the document \"none.xib\"");
  CHECK_NOT_CONTAINS(missing.out, "document.errors");
  CHECK_CONTAINS(runTool({"--compile"}).out, "Missing value");
}

TEST("sections of a successful run") {
  std::vector<std::string> options = Target;
  options.insert(options.end(), {"--errors", "--warnings", "--notices",
                                 "--output-format", "xml1"});
  const harness::Result result = harness::runTool({"--version"});
  CHECK_CONTAINS(result.out, "<key>bundle-version</key>");
  CHECK_CONTAINS(result.out, "<string>25509</string>");

  const std::string input = ut::tmpDir() + "/menu.xib";
  REQUIRE(ut::writeFile(input, readData("menus/menu.xib")));
  options.insert(options.end(),
                 {"--compile", ut::tmpDir() + "/menu.nib", input});
  const harness::Result compiled = runTool(options);
  CHECK_EQ(compiled.status, 0);
  plist::Value value;
  REQUIRE(plist::parse(compiled.out, value));
  CHECK_EQ(value.size(), 3u);
  CHECK(value["com.apple.ibtool.document.errors"].isDict());
}

TEST("options that do not fit the document are refused") {
  const std::string document = readData("menus/menu.xib");
  const struct {
    std::vector<std::string> options;
    const char *message;
  } rows[] = {
      {{}, "--minimum-deployment-target is required"},
      {{"--minimum-deployment-target", "10.12"}, "below macOS 10.13"},
      {{"--minimum-deployment-target", "x"}, "is not a version"},
      {{"--minimum-deployment-target", "14.0", "--target-device", "iphone"},
       "macOS xibs do not support target device type \"iphone\"."},
      {{"--minimum-deployment-target", "14.0", "--flatten", "NO"}, "flatten"},
      {{"--minimum-deployment-target", "14.0", "--platform", "iphoneos"},
       "platform"},
  };
  for (const auto &row : rows) {
    ut::Context context(row.message);
    const harness::Result result = compile("menu.xib", document, row.options);
    CHECK_EQ(result.status, 1);
    CHECK_CONTAINS(result.out, row.message);
  }

  const harness::Result ios = compile(
      "menu.xib",
      harness::change(document, "Cocoa.XIB", "CocoaTouch.XIB"),
      {"--minimum-deployment-target", "14.0", "--target-device", "mac"});
  CHECK_CONTAINS(ios.out,
                 "iOS xibs do not support target device type \"mac\".");

  REQUIRE(ut::writeFile(ut::tmpDir() + "/Base.lproj/menu.xib", document));
  const harness::Result wrong = runTool(
      {"--minimum-deployment-target", "14.0", "--compilation-directory",
       ut::tmpDir(), ut::tmpDir() + "/Base.lproj/menu.xib"});
  CHECK_CONTAINS(wrong.out, "only compiled with --compile");
}

TEST("a failed run removes the products of an earlier one") {
  const std::string document = readData("menus/menu.xib");
  std::vector<std::string> options = Target;
  options.insert(options.end(), {"--output-partial-info-plist",
                                 ut::tmpDir() + "/out/partial.plist"});
  REQUIRE(compile("menu.xib", document, options).status == 0);
  CHECK(ut::pathExists(ut::tmpDir() + "/out/menu.nib"));
  CHECK(readPlist(ut::tmpDir() + "/out/partial.plist").isDict());

  REQUIRE(compile("menu.xib", harness::change(document, "tag=\"7\"",
                                              "tag=\"x\""),
                  options)
              .status == 1);
  CHECK(!ut::pathExists(ut::tmpDir() + "/out/menu.nib"));
  CHECK(!ut::pathExists(ut::tmpDir() + "/out/partial.plist"));
}

TEST("the partial Info.plist lists the font file of the document") {
  const std::string document = readData("ios/custom-fonts.xib");
  const std::string path = ut::tmpDir() + "/out/partial.plist";
  std::vector<std::string> options = {"--minimum-deployment-target", "17.0",
                                      "--target-device", "iphone",
                                      "--output-partial-info-plist", path};
  REQUIRE(compile("x.xib", document, options).status == 0);
  CHECK(readPlist(path)["UIAppFonts"].type == plist::Value::NONE);
  options.push_back("--auto-activate-custom-fonts");
  REQUIRE(compile("x.xib", document, options).status == 0);
  const plist::Value info = readPlist(path);
  CHECK_EQ(info["UIAppFonts"].size(), 1u);
  CHECK_EQ(info["UIAppFonts"][0].string, "Georgia.ttf");
}

TEST("a folder that is not a compiled storyboard stays") {
  const std::string folder = ut::tmpDir() + "/out/main.storyboardc";
  REQUIRE(ut::writeFile(folder + "/keep.txt", "mine"));
  const harness::Result result =
      compile("main.storyboard", readData("menus/main.storyboard"), Target);
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.out, "is not a compiled storyboard");
  CHECK(ut::pathExists(folder + "/keep.txt"));
}

TEST("storyboard, strings files and --link") {
  const std::string dir = ut::tmpDir();
  REQUIRE(ut::writeFile(dir + "/de.strings", "\"itm-1.title\" = \"x\";\n"));
  REQUIRE(ut::makeDirs(dir + "/out"));
  REQUIRE(ut::makeDirs(dir + "/Base.lproj"));
  REQUIRE(ut::writeFile(dir + "/Base.lproj/main.storyboard",
                        readData("menus/main.storyboard")));
  const std::string out = dir + "/out/Base.lproj";
  REQUIRE(ut::makeDirs(out));
  std::vector<std::string> options = Target;
  options.insert(options.end(),
                 {"--companion-strings-file", "de:" + dir + "/de.strings",
                  "--compilation-directory", out,
                  dir + "/Base.lproj/main.storyboard"});
  REQUIRE(runTool(options).status == 0);

  const std::string compiled = out + "/main.storyboardc";
  const plist::Value info = readPlist(compiled + "/Info.plist");
  CHECK_EQ(info["NSStoryboardMainMenu"].string, "MainMenu");
  CHECK_EQ(info["NSStoryboardVersion"].string, "1");
  CHECK_EQ(readPlist(compiled + "/StringsFiles.plist")["de"].string,
           dir + "/de.strings");

  const std::string app = dir + "/app";
  REQUIRE(runTool({"--link", app, compiled}).status == 0);
  CHECK(ut::pathExists(app + "/Base.lproj/main.storyboardc/MainMenu.nib"));
  CHECK(!ut::pathExists(app +
                        "/Base.lproj/main.storyboardc/StringsFiles.plist"));
  CHECK_EQ(read(app + "/de.lproj/main.strings"), "\"itm-1.title\" = \"x\";\n");

  // A file that is no strings file is not copied, and nothing else is left.
  REQUIRE(ut::writeFile(dir + "/de.strings", "not one"));
  const harness::Result bad = runTool({"--link", app, compiled});
  CHECK_EQ(bad.status, 1);
  CHECK_CONTAINS(bad.out, "is not a strings file");
  CHECK(!ut::pathExists(app + "/Base.lproj/main.storyboardc"));
  CHECK(!ut::pathExists(app + "/de.lproj/main.strings"));

  CHECK_EQ(runTool({"--link", app, dir + "/none.storyboardc"}).status, 1);
}

TEST("strings are localizable if the document or the NIB is in Base.lproj") {
  const std::string dir = ut::tmpDir();
  REQUIRE(ut::makeDirs(dir + "/out/Base.lproj"));
  const std::string xib = readData("menus/menu.xib");
  REQUIRE(ut::writeFile(dir + "/Base.lproj/menu.xib", xib));
  REQUIRE(ut::writeFile(dir + "/menu.xib", xib));
  for (const bool base : {false, true})
    for (const bool output : {false, true}) {
      const std::string nib =
          dir + (output ? "/out/Base.lproj/menu.nib" : "/out/menu.nib");
      std::vector<std::string> options = Target;
      options.insert(options.end(),
                     {"--compile", nib,
                      dir + (base ? "/Base.lproj/menu.xib" : "/menu.xib")});
      REQUIRE(runTool(options).status == 0);
      CHECK_EQ(read(nib).find("NSLocalizableString") != std::string::npos,
               base || output);
    }
}

TEST("of two strings files for one language the last one counts") {
  const std::string dir = ut::tmpDir();
  REQUIRE(ut::writeFile(dir + "/second.strings", "second"));
  REQUIRE(ut::writeFile(dir + "/menu.xib", readData("menus/menu.xib")));
  REQUIRE(ut::makeDirs(dir + "/out/Base.lproj"));
  std::vector<std::string> options = Target;
  options.insert(options.end(),
                 {"--companion-strings-file", "de:" + dir + "/none.strings",
                  "--companion-strings-file", "de:" + dir + "/second.strings",
                  "--compile", dir + "/out/Base.lproj/menu.nib",
                  dir + "/menu.xib"});
  REQUIRE(runTool(options).status == 0);
  CHECK_EQ(read(dir + "/out/de.lproj/menu.strings"), "second");
}

TEST("a failed run keeps what it only read") {
  const std::string dir = ut::tmpDir();
  const std::string app = dir + "/app";
  const std::string in = dir + "/Main.storyboardc";
  REQUIRE(ut::writeFile(dir + "/Base.lproj/Main.storyboard",
                        readData("menus/main.storyboard")));
  std::vector<std::string> options = Target;
  options.insert(options.end(), {"--compilation-directory", dir,
                                 dir + "/Base.lproj/Main.storyboard"});
  REQUIRE(runTool(options).status == 0);

  // What the name of an input that is no storyboard points to stays.
  REQUIRE(ut::writeFile(app + "/notes.txt", "keep"));
  REQUIRE(ut::writeFile(dir + "/bad/notes.txt", "x"));
  CHECK_EQ(runTool({"--link", app, dir + "/bad/notes.txt"}).status, 1);
  CHECK_EQ(read(app + "/notes.txt"), "keep");

  REQUIRE(ut::writeFile(dir + "/de.strings", "x"));
  REQUIRE(ut::writeFile(dir + "/menu.xib", "not a document"));
  REQUIRE(ut::makeDirs(dir + "/out/Base.lproj"));
  options = Target;
  options.insert(options.end(),
                 {"--companion-strings-file", "de:" + dir + "/de.strings",
                  "--output-partial-info-plist", dir + "/de.strings",
                  "--compile", dir + "/out/Base.lproj/menu.nib",
                  dir + "/menu.xib"});
  CHECK_EQ(runTool(options).status, 1);
  CHECK_EQ(read(dir + "/de.strings"), "x");
}

TEST("linking writes no partial Info.plist") {
  const std::string dir = ut::tmpDir();
  const std::string app = dir + "/app";
  const std::string in = dir + "/Main.storyboardc";
  REQUIRE(ut::writeFile(dir + "/Base.lproj/Main.storyboard",
                        readData("menus/main.storyboard")));
  std::vector<std::string> options = Target;
  options.insert(options.end(), {"--compilation-directory", dir,
                                 dir + "/Base.lproj/Main.storyboard"});
  REQUIRE(runTool(options).status == 0);

  REQUIRE(runTool({"--link", app, "--output-partial-info-plist",
                   dir + "/partial.plist", in})
              .status == 0);
  CHECK(!ut::pathExists(dir + "/partial.plist"));

  // Neither a run that works nor one that fails touches the path.
  REQUIRE(ut::writeFile(dir + "/partial.plist", "keep"));
  CHECK_EQ(runTool({"--link", app, "--output-partial-info-plist",
                    dir + "/partial.plist", in})
               .status,
           0);
  CHECK_EQ(read(dir + "/partial.plist"), "keep");
  CHECK_EQ(runTool({"--link", app, "--output-partial-info-plist",
                    dir + "/partial.plist", dir + "/none.storyboardc"})
               .status,
           1);
  CHECK_EQ(read(dir + "/partial.plist"), "keep");
}

TEST("companion strings of a XIB go beside its folder") {
  const std::string dir = ut::tmpDir();
  REQUIRE(ut::writeFile(dir + "/de.strings", "x"));
  REQUIRE(ut::writeFile(dir + "/Base.lproj/menu.xib",
                        readData("menus/menu.xib")));
  REQUIRE(ut::makeDirs(dir + "/out/Base.lproj"));
  std::vector<std::string> options = Target;
  options.insert(options.end(),
                 {"--companion-strings-file", "de:" + dir + "/de.strings",
                  "--compile", dir + "/out/Base.lproj/menu.nib",
                  dir + "/Base.lproj/menu.xib"});
  REQUIRE(runTool(options).status == 0);
  CHECK_EQ(read(dir + "/out/de.lproj/menu.strings"), "x");

  options[options.size() - 2] = dir + "/out/menu.nib";
  const harness::Result result = runTool(options);
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.out, "does not end with Base.lproj");
}

namespace {

// The files below 'dir', by their paths from there, and their contents.
std::map<std::string, std::string> readTree(const std::string &dir,
                                            const std::string &prefix = "") {
  std::map<std::string, std::string> files;
  std::vector<std::string> entries;
  REQUIRE(util::listDirectory(dir, entries));
  for (const std::string &entry : entries) {
    const std::string path = dir + "/" + entry;
    if (util::isDirectory(path)) {
      const auto below = readTree(path, prefix + entry + "/");
      files.insert(below.begin(), below.end());
    } else {
      files[prefix + entry] = read(path);
    }
  }
  return files;
}

} // unnamed namespace

TEST("a storyboard with a file for each system is compiled again and linked") {
  const std::string dir = ut::tmpDir();
  const std::string input = dir + "/in/Base.lproj/named.storyboard";
  const std::string compiled = dir + "/named.storyboardc";
  const std::string view = "vc0-00-001-view-vw0-00-001.nib/";
  const std::string controller = "UIViewController-vc0-00-001.nib/";
  std::map<std::string, std::string> first;
  for (int run = 0; run < 2; ++run) {
    std::string text = readData("launch/named.storyboard");
    if (run)
      text = harness::change(text, "green=\"0.50199997425079346\"",
                             "green=\"0.25\"");
    REQUIRE(ut::writeFile(input, text));
    const harness::Result result =
        runTool({"--target-device", "iphone", "--minimum-deployment-target",
                 "12.0", "--compilation-directory", dir, input});
    REQUIRE(result.status == 0);
    if (!run)
      first = readTree(compiled);
  }
  const std::map<std::string, std::string> second = readTree(compiled);
  std::vector<std::string> names;
  for (const auto &file : second)
    names.push_back(file.first);
  CHECK(names == (std::vector<std::string>{
                     "Info.plist", controller + "objects-13.0+.nib",
                     controller + "runtime.nib", view + "objects-13.0+.nib",
                     view + "runtime.nib"}));
  // The second run replaced what the first one wrote.
  CHECK(second.at(view + "runtime.nib") != first.at(view + "runtime.nib"));
  CHECK(second.at(view + "objects-13.0+.nib") !=
        first.at(view + "objects-13.0+.nib"));

  REQUIRE(runTool({"--link", dir + "/app", compiled}).status == 0);
  CHECK(readTree(dir + "/app/named.storyboardc") == second);
}

// The borders between the versions of Xcode are only known so far.
TEST("a text view depends on the version of Xcode") {
  const struct {
    const char *version;
    const char *resizable; // NSTVFlags, null if refused
    bool textColor;        // whether a text view without one gets one
  } rows[] = {{"11134", "132", true}, {"11135", nullptr, true},
              {"11191", "134", true}, {"13000", "134", true},
              {"13122", "132", true}, {"14200", "132", true},
              {"14201", nullptr, true}, {"14269", "132", false}};
  for (const auto &row : rows) {
    ut::Context context(std::string("toolsVersion ") + row.version);
    std::string text = harness::change(
        harness::readData("windows/texts.xib"), "toolsVersion=\"11762\"",
        std::string("toolsVersion=\"") + row.version + "\"");
    // The second text view has no colors. Without the attribute, its
    // resizing depends on the version.
    text = harness::change(text, "verticallyResizable=\"YES\" id=\"txv-2\"",
                           "id=\"txv-2\"");
    // The first one resizes horizontally, which needs the other too.
    text = harness::change(text, "horizontallyResizable=\"YES\" ", "");
    const harness::Result result = harness::compile(
        "texts.xib", text,
        {"--target-device", "mac", "--minimum-deployment-target", "14.0"});
    CHECK_EQ(result.status, row.resizable ? 0 : 1);
    if (!row.resizable || result.status != 0)
      continue;
    const resources::NibArchive nib = harness::readNib("menu.nib");
    std::vector<size_t> views;
    for (size_t i = 0; i < nib.objects.size(); ++i)
      if (harness::get(nib, i, "NSTVFlags") != "-")
        views.push_back(i);
    REQUIRE(views.size() == 4);
    CHECK_EQ(harness::get(nib, views[1], "NSTVFlags"), row.resizable);
    CHECK_EQ(harness::get(nib, views[1], "NSTextViewTextColor") != "-",
             row.textColor);
  }
}

// Below 15.0, a view that is selected later has more room beside mini tabs.
TEST("a selected view of a tab view depends on the target") {
  const struct {
    const char *height, *target;
    int status;
  } rows[] = {{"74", "14.0", 0}, {"65", "14.0", 1},
              {"74", "15.0", 1}, {"65", "15.0", 0}};
  for (const auto &row : rows) {
    ut::Context context(std::string(row.height) + " for " + row.target);
    std::string text = harness::change(
        harness::readData("windows/tabs.xib"),
        "type=\"bottomTabsBezelBorder\"",
        "controlSize=\"mini\" type=\"bottomTabsBezelBorder\"");
    const std::string frame =
        "<rect key=\"frame\" x=\"10\" y=\"7\" width=\"160\" height=\"";
    // The first item and the selected one, in this order.
    text = harness::change(text, frame + "62\"", frame + "65\"");
    text = harness::change(text, frame + "62\"", frame + row.height + "\"");
    CHECK_EQ(harness::compile("tabs.xib", text,
                              {"--target-device", "mac",
                               "--minimum-deployment-target", row.target})
                 .status,
             row.status);
  }
}
