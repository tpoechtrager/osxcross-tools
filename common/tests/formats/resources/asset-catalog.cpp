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

// Asset catalogs (formats/resources/asset-catalog.h). The messages and their
// positions are those of actool of Xcode 27.3 for the same catalogs.

#include <algorithm>
#include <string>
#include <vector>

#include "common/base/util/file.h"
#include "common/formats/resources/asset-catalog.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

const std::string Info = "\"info\": {\"author\": \"xcode\", \"version\": 1}";

std::string root() { return ut::tmpDir() + "/A.xcassets"; }

// Writes a file below the catalog, with its folders.
void put(const std::string &path, const std::string &text = std::string()) {
  const std::string full = root() + "/" + path;
  REQUIRE(util::makeDirectories(util::getDirName(full)));
  REQUIRE(ut::writeFile(full, text));
}

// A set with a Contents.json of "info" and the members 'body'.
void putSet(const std::string &folder, const std::string &body) {
  put(folder + "/Contents.json", "{" + Info + (body.empty() ? "" : ", ") +
                                     body + "}");
}

resources::CatalogContents read() {
  resources::CatalogContents contents;
  resources::readAssetCatalogs({root()}, contents);
  return contents;
}

// One line per problem, without the folder of the test.
std::string problems(const resources::CatalogContents &contents) {
  std::string out;

  for (const resources::CatalogProblem &problem : contents.problems) {
    std::string location = problem.location;

    if (location.compare(0, root().size(), root()) == 0)
      location.erase(0, root().size());

    out += std::to_string(problem.type) + " " + location + ": " +
           problem.message + "\n";
  }

  return out;
}

std::string names(const resources::CatalogContents &contents) {
  std::string out;

  for (const resources::CatalogSet &set : contents.sets)
    out += set.name + "(" + set.suffix + ") ";

  return out;
}

std::string number(const resources::CatalogNumber &value) {
  return value.text + "/" + std::to_string(value.form);
}

} // unnamed namespace

TEST("catalog sets, namespaces and the order") {
  put("Contents.json", "{" + Info + "}");
  put("Space/Contents.json",
      "{" + Info +
          ", \"properties\": {\"provides-namespace\": true, "
          "\"on-demand-resource-tags\": [\"level1\"]}}");
  putSet("Space/Sub/Deep.colorset", "\"colors\": []");
  put("Plain/Contents.json", "{" + Info + "}");
  putSet("Plain/b.imageset", "\"images\": []");
  putSet("Zed.dataset", "\"data\": []");
  putSet("10.9 Fix.imageset", "\"images\": []");
  put("Version 1.0/Contents.json", "{" + Info + "}");
  putSet("Version 1.0/a.appiconset", "\"images\": []");
  put("Plain/.DS_Store", "x");
  put("Plain/b.imageset/._Contents.json", "x");

  const resources::CatalogContents contents = read();
  CHECK_EQ(names(contents),
           "10.9 Fix(imageset) b(imageset) Space/Deep(colorset) "
           "a(appiconset) Zed(dataset) ");
  CHECK_EQ(problems(contents), "");
  CHECK_EQ(contents.sets[2].path, "Space/Sub/Deep.colorset");
  CHECK_EQ(contents.sets[2].folder, root() + "/Space/Sub/Deep.colorset");
  REQUIRE(contents.sets[2].onDemandTags.size() == 1u);
  CHECK(contents.sets[1].onDemandTags.empty());
  CHECK(std::find(contents.inputs.begin(), contents.inputs.end(),
                  root() + "/Plain/b.imageset/Contents.json") !=
        contents.inputs.end());
}

TEST("color set components as written") {
  putSet("C.colorset",
         "\"colors\": [{\"idiom\": \"universal\", \"color\": {"
         "\"color-space\": \"srgb\", \"components\": {\"red\": \"1\", "
         "\"green\": \"1.0\", \"blue\": \"0xFF\", \"alpha\": 0.5}}},"
         "{\"idiom\": \"mac\", \"appearances\": ["
         "{\"appearance\": \"luminosity\", \"value\": \"dark\"}], "
         "\"color\": {\"color-space\": \"gray-gamma-22\", "
         "\"components\": {\"white\": \"-0.100\", \"alpha\": \"1\"}}},"
         "{\"idiom\": \"universal\", \"color\": {\"platform\": \"ios\", "
         "\"reference\": \"systemBlueColor\"}}, {\"idiom\": \"universal\"}]");

  const resources::CatalogContents contents = read();
  CHECK_EQ(problems(contents), "");
  REQUIRE(contents.sets.size() == 1u);
  const std::vector<resources::CatalogEntry> &entries =
      contents.sets[0].entries;
  REQUIRE(entries.size() == 4u);
  CHECK_EQ(number(entries[0].color.red), "1/1");
  CHECK_EQ(number(entries[0].color.green), "1.0/2");
  CHECK_EQ(number(entries[0].color.blue), "0xFF/3");
  CHECK_EQ(number(entries[0].color.alpha), "0.5/4");
  CHECK_EQ(number(entries[1].color.white), "-0.100/2");
  CHECK_EQ(entries[1].appearances[0].value, "dark");
  CHECK_EQ(entries[2].color.reference, "systemBlueColor");
  CHECK_EQ(entries[2].color.platform, "ios");
  CHECK(!entries[3].hasColor);
}

TEST("image set entries and properties") {
  putSet("I.imageset",
         "\"images\": [{\"idiom\": \"iphone\", \"scale\": \"2x\", "
         "\"filename\": \"a.png\", \"display-gamut\": \"display-P3\", "
         "\"language-direction\": \"right-to-left\", "
         "\"width-class\": \"regular\", \"height-class\": \"compact\", "
         "\"graphics-feature-set\": \"metal1v2\", \"memory\": \"1GB\", "
         "\"locale\": \"de\", \"subtype\": \"1792\", "
         "\"screen-width\": \"<=145\", \"resizing\": {\"mode\": \"9-part\", "
         "\"center\": {\"mode\": \"tile\", \"width\": 4, \"height\": 3}, "
         "\"cap-insets\": {\"top\": 10, \"left\": 11, \"bottom\": 7, "
         "\"right\": 9}}}], \"properties\": {"
         "\"template-rendering-intent\": \"original\", "
         "\"preserves-vector-representation\": true, "
         "\"compression-type\": \"lossy\", \"localizable\": true, "
         "\"on-demand-resource-tags\": [\"x\"]}");
  put("I.imageset/a.png", "png");
  put("J.imageset/Contents.json",
      "{\"info\": {\"author\": \"xcode\", \"version\": 1, "
      "\"template-rendering-intent\": \"template\"}, \"images\": []}");

  const resources::CatalogContents contents = read();
  CHECK_EQ(problems(contents), "");
  REQUIRE(contents.sets.size() == 2u);
  const resources::CatalogSet &set = contents.sets[0];
  CHECK_EQ(set.templateIntent, "original");
  CHECK_EQ(set.compressionType, "lossy");
  CHECK(set.preservesVector);
  CHECK(set.localizable);
  CHECK_EQ(contents.sets[1].templateIntent, "template");
  REQUIRE(set.entries.size() == 1u);
  const resources::CatalogEntry &entry = set.entries[0];
  CHECK_EQ(entry.filename, "a.png");
  CHECK_EQ(entry.scale, 2);
  CHECK_EQ(entry.displayGamut, "display-P3");
  CHECK_EQ(entry.languageDirection, "right-to-left");
  CHECK_EQ(entry.heightClass, "compact");
  CHECK_EQ(entry.subtype, "1792");
  CHECK_EQ(entry.screenWidth, "<=145");
  CHECK(entry.hasResizing);
  CHECK_EQ(entry.resizing.centerMode, "tile");
  CHECK_EQ(number(entry.resizing.top), "10/4");
  CHECK_EQ(number(entry.resizing.right), "9/4");
}

TEST("app icon, data and icon sets") {
  putSet("AppIcon.appiconset",
         "\"images\": [{\"idiom\": \"universal\", \"platform\": \"ios\", "
         "\"size\": \"83.5x83.5\", \"filename\": \"i.png\", "
         "\"role\": \"appLauncher\"}], "
         "\"properties\": {\"pre-rendered\": true}");
  put("AppIcon.appiconset/i.png");
  putSet("D.dataset",
         "\"data\": [{\"idiom\": \"universal\", \"filename\": \"x.bin\", "
         "\"universal-type-identifier\": \"public.plain-text\"}]");
  put("D.dataset/x.bin");
  put("doc.iconset/icon_16x16.png");
  put("doc.iconset/icon_16x16@2x.png");
  put("doc.iconset/other.png");

  const resources::CatalogContents contents = read();
  CHECK_EQ(problems(contents),
           "3 :./doc.iconset: The icon set \"doc\" has an unassigned "
           "child.\n");
  REQUIRE(contents.sets.size() == 3u);
  CHECK(contents.sets[0].preRendered);
  CHECK_EQ(contents.sets[0].entries[0].size, "83.5x83.5");
  CHECK_EQ(contents.sets[1].entries[0].dataType, "public.plain-text");
  const resources::CatalogSet &icons = contents.sets[2];
  REQUIRE(icons.entries.size() == 2u);
  CHECK_EQ(icons.entries[0].filename, "icon_16x16.png");
  CHECK_EQ(icons.entries[0].scale, 1);
  CHECK_EQ(icons.entries[1].size, "16x16");
  CHECK_EQ(icons.entries[1].scale, 2);
}

TEST("missing files, unassigned children and duplicate names") {
  putSet("NoFile.imageset",
         "\"images\": [{\"idiom\": \"universal\", \"filename\": "
         "\"gone.png\", \"scale\": \"1x\"}]");
  putSet("Unassigned.imageset",
         "\"images\": [{\"idiom\": \"universal\", \"filename\": \"a.png\"}]");
  put("Unassigned.imageset/a.png");
  put("Unassigned.imageset/stray 2.png");
  put("Unassigned.imageset/stray@2x.png");
  put("Unassigned.imageset/Contents 2.json");
  put("Sub/Contents.json", "{" + Info + "}");
  putSet("Sub/Twin.colorset", "\"colors\": []");
  putSet("Twin.colorset", "\"colors\": []");
  putSet("Twin.imageset", "\"images\": []");
  put("Plain/loose.png");

  const resources::CatalogContents contents = read();
  CHECK_EQ(
      problems(contents),
      "4 :./NoFile.imageset/[universal][][][1x][][][][][][][][][][]: The file "
      "\"gone.png\" for the image set \"NoFile\" does not exist.\n"
      "3 :./Plain: The file \"loose.png\" is not in a set.\n"
      "3 :./Unassigned.imageset: The file \"Contents 2.json\" is not used.\n"
      "3 :./Unassigned.imageset/(null)[2d][stray 2.png]: The image set "
      "\"Unassigned\" has 2 unassigned children.\n"
      "7 :./Sub/Twin.colorset: The color set name \"Twin\" is used by "
      "multiple color sets.\n"
      "7 :./Twin.colorset: The color set name \"Twin\" is used by multiple "
      "color sets.\n");
  CHECK_EQ(contents.sets[0].entries[0].filename, "");
}

TEST("unsupported types, keys and values are reported") {
  putSet("Odd.widgetset", "");
  put("App.icon/icon.json", "{}");
  putSet("S.symbolset", "\"symbols\": []");
  putSet("I.imageset",
         "\"images\": [{\"idiom\": \"fridge\", \"scale\": \"4x\", "
         "\"alignment-insets\": {}}], \"new\": 1, \"properties\": "
         "{\"provides-namespace\": true}");
  putSet("C.colorset",
         "\"colors\": [{\"color\": {\"color-space\": \"cmyk\", "
         "\"components\": {\"red\": \"red\", \"cyan\": \"1\"}}}]");

  const resources::CatalogContents contents = read();
  CHECK_EQ(
      problems(contents),
      "0 :./App.icon: \"App.icon\" has the unsupported type \"icon\".\n"
      "1 :./C.colorset: Unsupported value of "
      "\"colors[0].color.color-space\": \"cmyk\".\n"
      "2 :./C.colorset: Not a number in "
      "\"colors[0].color.components.red\": \"red\".\n"
      "1 :./C.colorset: Unsupported key "
      "\"colors[0].color.components.cyan\": \"1\".\n"
      "1 :./I.imageset: Unsupported key \"properties.provides-namespace\": "
      "\"true\".\n"
      "1 :./I.imageset: Unsupported value of \"images[0].idiom\": "
      "\"fridge\".\n"
      "1 :./I.imageset: Unsupported value of \"images[0].scale\": \"4x\".\n"
      "1 :./I.imageset: Unsupported key \"images[0].alignment-insets\": "
      "\"{...}\".\n"
      "1 :./I.imageset: Unsupported key \"new\": \"1\".\n"
      "0 :./Odd.widgetset: \"Odd.widgetset\" has the unsupported type "
      "\"widgetset\".\n"
      "0 :./S.symbolset: \"S.symbolset\" has the unsupported type "
      "\"symbolset\".\n");
}

TEST("damaged input") {
  put("Broken.colorset/Contents.json", "{\"colors\": [ }");
  put("Array.colorset/Contents.json", "[]");
  put("Empty.imageset/a.png");
  put("Latin.colorset/Contents.json", "{\"\xe4\": 1}");
  putSet("Twice.colorset", "\"colors\": 1, \"colors\": []");
  putSet("Type.imageset", "\"images\": [1, {\"scale\": 2}]");
  put("Bom.colorset/Contents.json", "\xef\xbb\xbf{\"colors\": []}");

  const resources::CatalogContents contents = read();
  CHECK_EQ(
      problems(contents),
      "2 : The Contents.json describing the \"Array.colorset\" is not valid "
      "JSON.\n"
      "2 : The Contents.json describing the \"Broken.colorset\" is not valid "
      "JSON.\n"
      "2 :./Empty.imageset: \"Empty.imageset\" has no Contents.json.\n"
      "2 : The Contents.json describing the \"Latin.colorset\" is not valid "
      "JSON.\n"
      "2 :./Twice.colorset: Repeated key \"colors\".\n"
      "2 :./Type.imageset: Wrong type of \"images[0]\": \"1\".\n"
      "2 :./Type.imageset: Wrong type of \"images[1].scale\": \"2\".\n");
  CHECK_EQ(names(contents), "Bom(colorset) Twice(colorset) Type(imageset) ");
}

TEST("references and links that leave a set") {
  REQUIRE(ut::writeFile(ut::tmpDir() + "/outside.png", "x"));
  putSet("I.imageset",
         "\"images\": [{\"filename\": \"../../outside.png\"}, "
         "{\"filename\": \"link.png\"}]");
  REQUIRE(util::makeSymlink("../../outside.png",
                            root() + "/I.imageset/link.png"));
  REQUIRE(util::makeSymlink(".", root() + "/loop"));

  const resources::CatalogContents contents = read();
  CHECK_EQ(problems(contents),
           "6 :./I.imageset: \"link.png\" is a symbolic link, which is not "
           "read.\n"
           "6 :./I.imageset: The file name \"../../outside.png\" leaves the "
           "folder of the set.\n"
           "6 : \"loop\" is a symbolic link, which is not read.\n");
  REQUIRE(contents.sets.size() == 1u);
  CHECK_EQ(contents.sets[0].entries[0].filename, "");
  CHECK_EQ(contents.sets[0].entries[1].filename, "");
}

TEST("limits and missing catalogs") {
  std::string path = "d";

  for (int i = 0; i < 70; ++i)
    path += "/d";

  put(path + "/x.colorset/Contents.json", "{}");
  put("Big.colorset/Contents.json", std::string((16u << 20) + 1, ' '));

  resources::CatalogContents contents;
  resources::readAssetCatalogs({ut::tmpDir() + "/no.xcassets", root()},
                               contents);
  CHECK(contents.sets.empty());
  REQUIRE(contents.problems.size() == 3u);
  CHECK_EQ(contents.problems[0].type, resources::PROBLEM_MISSING_INPUT);
  CHECK_EQ(contents.problems[1].type, resources::PROBLEM_LIMIT);
  CHECK_EQ(contents.problems[2].type, resources::PROBLEM_LIMIT);
}
