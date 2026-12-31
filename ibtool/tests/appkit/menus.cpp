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

// The NIBs of menus. The values come from Apple's outputs for the documents
// of the corpus (report/2026-12-30), not from a run of Apple's tool for these
// documents.

#include "harness/nib-query.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

using harness::change;
using harness::compile;
using harness::findTitled;
using harness::get;
using harness::getObjects;
using harness::readData;
using harness::readNib;

namespace {

const std::vector<std::string> Options = {"--minimum-deployment-target",
                                          "14.0"};

resources::NibArchive compileMenu(const std::string &document,
                                  const char *target = "14.0") {
  const harness::Result result = compile(
      "menu.xib", document, {"--minimum-deployment-target", target});
  CHECK_EQ(result.out, "");
  REQUIRE(result.status == 0);
  return readNib("menu.nib");
}

resources::NibArchive compileStoryboard(const std::string &document,
                                        const char *target) {
  const harness::Result result = compile(
      "main.storyboard", document, {"--minimum-deployment-target", target});
  CHECK_EQ(result.out, "");
  REQUIRE(result.status == 0);
  return readNib("main.storyboardc/MainMenu.nib");
}

} // unnamed namespace

TEST("values of menu items") {
  const resources::NibArchive nib = compileMenu(readData("menus/menu.xib"));
  const size_t about = findTitled(nib, "NSMenuItem", "About");
  CHECK_EQ(get(nib, about, "NSKeyEquivModMask"), "1572864");
  CHECK_EQ(get(nib, about, "NSTag"), "7");
  CHECK_EQ(get(nib, about, "NSMenuItemIdentifier"), "about");
  CHECK_EQ(get(nib, about, "NSKeyEquiv"), "");
  CHECK_EQ(get(nib, about, "NSIsDisabled"), "-");
  CHECK_EQ(get(nib, about, "NSAllowedForLimitedAppMode"), "-");

  const size_t disabled = findTitled(nib, "NSMenuItem", "Disabled");
  CHECK_EQ(get(nib, disabled, "NSIsDisabled"), "true");
  CHECK_EQ(get(nib, disabled, "NSKeyEquivModMask"), "1048576");

  const size_t alternate = findTitled(nib, "NSMenuItem", "Alternate");
  CHECK_EQ(get(nib, alternate, "NSIsAlternate"), "true");
  CHECK_EQ(get(nib, alternate, "NSKeyEquivModMask"), "393216");

  findTitled(nib, "NSMenuItem", "\tIndented");

  const size_t services = findTitled(nib, "NSMenuItem", "Services");
  CHECK_EQ(get(nib, services, "NSAction"), "submenuAction:");
  CHECK_EQ(get(nib, services, "NSSubmenu"), "NSMenu");
}

TEST("a separator has the modifiers of its mask") {
  const resources::NibArchive nib = compileMenu(readData("menus/menu.xib"));
  std::vector<std::string> masks;
  for (size_t i = 0; i < nib.objects.size(); ++i)
    if (get(nib, i, "NSIsSeparator") == "true") {
      CHECK_EQ(get(nib, i, "NSIsDisabled"), "true");
      masks.push_back(get(nib, i, "NSKeyEquivModMask"));
    }
  CHECK_EQ(masks, (std::vector<std::string>{"-", "1048576"}));
}

TEST("titles are localizable in Base.lproj") {
  const resources::NibArchive nib = compileMenu(readData("menus/menu.xib"));
  size_t localized = 0;
  for (size_t i = 0; i < nib.objects.size(); ++i)
    if (nib.classes[nib.objects[i].classIndex].name ==
        "NSLocalizableString") {
      ++localized;
      CHECK_NE(get(nib, i, "NS.bytes"), "");
    }
  CHECK_EQ(localized, 10u);
}

TEST("custom classes of a XIB") {
  std::string document = readData("menus/menu.xib");
  const resources::NibArchive nib = compileMenu(document);
  const std::vector<std::string> objects = getObjects(nib);
  CHECK_EQ(objects[0], "NSCustomObject NSApplication");
  CHECK_EQ(objects[1], "NSCustomObject _TtC4Demo8Delegate");

  // With "direct", objects of own classes are created by the NIB.
  document = change(document, "useAutolayout=\"YES\"",
                    "useAutolayout=\"YES\" "
                    "customObjectInstantitationMethod=\"direct\"");
  CHECK_EQ(getObjects(compileMenu(document))[1],
           "NSClassSwapper _TtC4Demo8Delegate");
}

TEST("--module replaces the module of the provider target") {
  const harness::Result result =
      compile("menu.xib", readData("menus/menu.xib"),
              {"--minimum-deployment-target", "14.0", "--module", "App"});
  REQUIRE(result.status == 0);
  CHECK_EQ(getObjects(readNib("menu.nib"))[1],
           "NSCustomObject _TtC3App8Delegate");
}

TEST("order of the objects of a storyboard") {
  const std::string document = readData("menus/main.storyboard");
  const std::vector<std::string> old = getObjects(
      compileStoryboard(document, "14.0"));
  CHECK_EQ(old, (std::vector<std::string>{
                    "NSCustomObject NSApplication",
                    "NSClassSwapper Delegate", "NSMenu ", "NSMenuItem Two",
                    "NSMenuItem One", "NSCustomObject NSApplication",
                    "NSMenu Main Menu", "NSMenuItem App", "NSMenu App",
                    "NSMenuItem First", "NSMenuItem Second",
                    "NSMenuItem Help", "NSMenu Help"}));

  const std::vector<std::string> current = getObjects(
      compileStoryboard(document, "15.0"));
  CHECK_EQ(current, (std::vector<std::string>{
                        "NSCustomObject NSApplication",
                        "NSClassSwapper Delegate", "NSMenu ",
                        "NSMenuItem One", "NSMenuItem Two",
                        "NSCustomObject NSApplication", "NSMenu Main Menu",
                        "NSMenuItem Help", "NSMenu Help", "NSMenuItem App",
                        "NSMenu App", "NSMenuItem Second",
                        "NSMenuItem First"}));
}

TEST("items with a submenu are marked below macOS 15 in storyboards") {
  const std::string document = readData("menus/main.storyboard");
  resources::NibArchive nib = compileStoryboard(document, "14.0");
  CHECK_EQ(get(nib, findTitled(nib, "NSMenuItem", "App"),
               "NSAllowedForLimitedAppMode"),
           "true");
  nib = compileStoryboard(document, "15.0");
  CHECK_EQ(get(nib, findTitled(nib, "NSMenuItem", "App"),
               "NSAllowedForLimitedAppMode"),
           "-");
}

TEST("an action for the First Responder has no destination") {
  const resources::NibArchive nib = compileMenu(readData("menus/menu.xib"));
  std::vector<std::string> destinations;
  for (size_t i = 0; i < nib.objects.size(); ++i)
    if (nib.classes[nib.objects[i].classIndex].name ==
        "NSNibControlConnector")
      destinations.push_back(get(nib, i, "NSDestination"));
  CHECK_EQ(destinations,
           (std::vector<std::string>{"NSCustomObject", "-"}));
}

TEST("what is not supported is refused and writes nothing") {
  const std::string document = readData("menus/menu.xib");
  const struct {
    const char *from, *to, *message;
  } rows[] = {
      {"tag=\"7\"", "tag=\"x\"", "\"tag\""},
      {"tag=\"7\"", "tag=\"7\" toolTip=\"\"", "\"toolTip\""},
      {"<items>", "<items><window id=\"w\"/>", "<window>"},
      {"title=\"Disabled\"", "title=\"Disabled\" customClass=\"X\"",
       "custom class"},
      {"identifier=\"macosx\"", "identifier=\"ios\"", "identifier"},
      {"isSeparatorItem=\"YES\" id=\"itm-3\"",
       "isSeparatorItem=\"YES\" title=\"x\" id=\"itm-3\"", "title"},
      {"target=\"del-1\"", "target=\"nothing\"", "target"},
      {"<point key=\"canvasLocation\"", "<point key=\"other\"", "<point"},
      {"<point key=\"canvasLocation\"",
       "<point key=\"canvasLocation\" z=\"1\"", "<point"},
      {"<items>", "<items><point key=\"canvasLocation\"/>", "<point"},
      {"<objects>", "<objects><menuItem id=\"loose\"/>", "not supported here"},
      {"isSeparatorItem=\"YES\" id=\"itm-3\"",
       "isSeparatorItem=\"YES\" state=\"on\" id=\"itm-3\"", "state"},
  };
  for (const auto &row : rows) {
    ut::Context context(row.to);
    const harness::Result result =
        compile("menu.xib", change(document, row.from, row.to), Options);
    CHECK_EQ(result.status, 1);
    CHECK_CONTAINS(result.out, "document.errors");
    CHECK_CONTAINS(result.out, row.message);
    CHECK(!ut::pathExists(ut::tmpDir() + "/out/menu.nib"));
  }
}

TEST("a second action or outlet of a property is refused") {
  const std::string document = readData("menus/menu.xib");
  const struct {
    const char *element, *message;
  } rows[] = {
      {"<action selector=", "is a second action"},
      {"<outlet property=", "is a second outlet"},
  };
  for (const auto &row : rows) {
    ut::Context context(row.element);
    const size_t at = document.find(row.element);
    REQUIRE(at != std::string::npos);
    std::string twice = document;
    const size_t length = document.find("/>", at) + 2 - at;
    twice.insert(at, change(document.substr(at, length), " id=\"", " id=\"x"));
    const harness::Result result = compile("menu.xib", twice, Options);
    CHECK_EQ(result.status, 1);
    CHECK_CONTAINS(result.out, row.message);
  }
}

TEST("an object without an id is refused") {
  const harness::Result result = compile(
      "menu.xib",
      change(readData("menus/menu.xib"), " id=\"fnt-1\"", ""), Options);
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.out, "without an id is not supported");
}

TEST("an AppKit class that the NIB would create itself is refused") {
  const std::string xib =
      change(change(readData("menus/menu.xib"), "useAutolayout=\"YES\"",
                    "useAutolayout=\"YES\" "
                    "customObjectInstantitationMethod=\"direct\""),
             "customClass=\"Delegate\"", "customClass=\"NSThing\"");
  const std::string storyboard =
      change(readData("menus/main.storyboard"), "customClass=\"Delegate\"",
             "customClass=\"NSThing\"");
  for (const bool scene : {false, true}) {
    const harness::Result result =
        compile(scene ? "main.storyboard" : "menu.xib",
                scene ? storyboard : xib, Options);
    CHECK_EQ(result.status, 1);
    CHECK_CONTAINS(result.out, "with the class \"NSThing\" is not supported");
  }
}

TEST("messages name the object") {
  const harness::Result result = compile(
      "menu.xib",
      change(readData("menus/menu.xib"), "tag=\"7\"", "tag=\"x\""), Options);
  CHECK_CONTAINS(result.out,
                 "menu.xib:itm-2: error: The value \"x\" of the attribute "
                 "\"tag\" of <menuItem> is not supported. [12]\n");
}
