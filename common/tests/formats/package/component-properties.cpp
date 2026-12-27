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

#include "common/formats/package/component-properties.h"

#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

void writeBundle(const std::string &infoPlist, const std::string &id,
                 const std::string &keys = std::string()) {
  REQUIRE(ut::writeFile(infoPlist,
                        "<plist version=\"1.0\"><dict>"
                        "<key>CFBundleIdentifier</key><string>" +
                            id + "</string>" + keys + "</dict></plist>\n"));
}

package::Tree collect(const std::string &root) {
  package::Tree tree;
  std::string refusal, error;
  REQUIRE(package::collectTree(root, package::TreeRules(), tree, refusal,
                               error));
  return tree;
}

std::vector<package::Bundle> find(const package::Tree &tree) {
  std::vector<package::Bundle> bundles;
  std::string error;
  REQUIRE(package::findBundles(tree, bundles, error));
  return bundles;
}

// An application with a helper, an extension and a versioned framework, and a
// bundle with a flat layout next to it.
std::string makeApps() {
  const std::string root = ut::tmpDir() + "/bundles";
  ut::removeAll(root);
  const std::string app = root + "/App.app/Contents";
  writeBundle(app + "/Info.plist", "x.app",
              "<key>CFBundleShortVersionString</key><string>1.0</string>"
              "<key>CFBundleVersion</key><integer>7</integer>");
  writeBundle(app + "/Helpers/Helper.app/Contents/Info.plist", "x.helper",
              "<key>CFBundleShortVersionString</key><string></string>");
  writeBundle(app + "/PlugIns/E.appex/Contents/Info.plist", "x.ext");
  const std::string framework = app + "/Frameworks/F.framework";
  writeBundle(framework + "/Versions/A/Resources/Info.plist", "x.fw");
  REQUIRE(ut::makeSymlink("A", framework + "/Versions/Current"));
  REQUIRE(ut::makeSymlink("Versions/Current/Resources",
                          framework + "/Resources"));
  writeBundle(root + "/Flat/Info.plist", "x.flat");
  // No bundles: without an identifier, unreadable, and a link that leads out.
  REQUIRE(ut::writeFile(root + "/NoId.app/Contents/Info.plist",
                        "<plist version=\"1.0\"><dict/></plist>\n"));
  REQUIRE(ut::writeFile(root + "/Garbage.app/Contents/Info.plist", "garbage"));
  writeBundle(ut::tmpDir() + "/outside.plist", "x.outside");
  REQUIRE(ut::makeDirs(root + "/Out.app/Contents"));
  REQUIRE(ut::makeSymlink(ut::tmpDir() + "/outside.plist",
                          root + "/Out.app/Contents/Info.plist"));
  return root;
}

} // unnamed namespace

TEST("bundles are found by their Info.plist, without their layout folders") {
  const package::Tree tree = collect(makeApps());
  const std::vector<package::Bundle> bundles = find(tree);
  std::string paths;

  for (const package::Bundle &bundle : bundles)
    paths += bundle.path + " " + bundle.id + "\n";

  REQUIRE(paths ==
          "App.app x.app\n"
          "App.app/Contents/Frameworks/F.framework x.fw\n"
          "App.app/Contents/Helpers/Helper.app x.helper\n"
          "App.app/Contents/PlugIns/E.appex x.ext\n"
          "Flat x.flat\n");
  REQUIRE(bundles[0].version.text == "7");
  REQUIRE(bundles[2].shortVersion.present);
  REQUIRE(!bundles[2].version.present);

  // A root that is a bundle is not listed, nor are its layout folders.
  const std::string app = ut::tmpDir() + "/bundles/App.app";
  REQUIRE(find(collect(app)).size() == 3);
}

TEST("a package version is three numbers of the short version of a bundle") {
  const char *const cases[][2] = {
      {"01.002", "1.2.0"},   {"abc", "0.0.0"},       {".5", "0.5.0"},
      {"3", "3.0.0"},        {"1.2.3.4", "1.2.3"},   {"1.0-beta", "1.0.0"},
      {"", "0"},             {"99999999999.1", "2147483647.1.0"}};

  for (const auto &test : cases) {
    package::Bundle bundle;
    bundle.shortVersion = package::PlistString(test[0]);
    REQUIRE(package::packageVersion(bundle) == test[1]);
  }

  REQUIRE(package::packageVersion(package::Bundle()) == "0");
}

TEST("the default component properties list the outermost bundles") {
  const package::Tree tree = collect(makeApps());
  const std::vector<package::Bundle> bundles = find(tree);
  const std::vector<package::ComponentProperties> list =
      package::defaultComponentProperties(bundles);

  REQUIRE(list.size() == 2);
  REQUIRE(list[0].path == "App.app");
  REQUIRE(list[0].children.size() == 3);
  REQUIRE(list[0].strictIdentifier);
  REQUIRE(!list[1].strictIdentifier);

  // Written and read again.
  const std::string document = package::writeComponentProperties(list);
  std::vector<package::ComponentProperties> read;
  std::string error;
  REQUIRE(package::readComponentProperties(document, read, error));
  REQUIRE(package::writeComponentProperties(read) == document);

  package::PackageInfo info;
  REQUIRE(package::applyComponentProperties(list, tree, bundles, info, error));
  REQUIRE(info.bundles.size() == 5);
  REQUIRE(info.bundles[0].path == "./App.app");
  const std::vector<std::string> outer = {"x.app", "x.flat"};
  REQUIRE(info.bundleVersion == outer);
  REQUIRE(info.upgradeBundle == outer);
  const std::vector<std::string> apps = {"x.app", "x.helper"};
  REQUIRE(info.strictIdentifier == apps);
  REQUIRE(info.relocate.empty());
}

TEST("a component property list sets the bundle lists and scripts") {
  const package::Tree tree = collect(makeApps());
  const std::vector<package::Bundle> bundles = find(tree);
  const std::string document =
      "<plist version=\"1.0\"><array>"
      "<dict><key>RootRelativeBundlePath</key><string>App.app</string>"
      "<key>BundleIsVersionChecked</key><true/></dict>"
      // The last dictionary of a path counts.
      "<dict><key>RootRelativeBundlePath</key>"
      "<string>./Flat/../App.app/</string>"
      "<key>BundleIsRelocatable</key><integer>1</integer>"
      "<key>BundleHasStrictIdentifier</key><string>x</string>"
      "<key>BundleOverwriteAction</key><string>Update</string>"
      "<key>BundlePreInstallScriptPath</key><string>bpre</string>"
      "<key>BundlePostInstallScriptPath</key><string>/bin/post</string>"
      "<key>BundlePreviousNames</key><array><string>Old.app</string></array>"
      "</dict></array></plist>";
  std::vector<package::ComponentProperties> list;
  package::PackageInfo info;
  std::string error;
  REQUIRE(package::readComponentProperties(document, list, error));
  REQUIRE(package::applyComponentProperties(list, tree, bundles, info, error));

  REQUIRE(info.bundles.size() == 1);
  REQUIRE(info.bundleVersion.empty());
  REQUIRE(info.strictIdentifier.empty());
  REQUIRE(info.relocate.size() == 1);
  REQUIRE(info.updateBundle.size() == 1);
  REQUIRE(info.upgradeBundle.empty());
  REQUIRE(info.previousBundleNames.size() == 1);
  REQUIRE(info.preinstall.size() == 1);
  REQUIRE(info.preinstall[0].file == "./bpre");
  REQUIRE(info.preinstall[0].componentId == "x.app");
  REQUIRE(info.preinstall[0].timeout == "21600");
  REQUIRE(info.postinstall[0].file == "./bin/post");
}

TEST("a component property list is refused with a reason") {
  const package::Tree tree = collect(makeApps());
  const std::vector<package::Bundle> bundles = find(tree);
  std::vector<package::ComponentProperties> list;
  package::PackageInfo info;
  std::string error;

  REQUIRE(!package::readComponentProperties("<plist><dict/></plist>", list,
                                            error));
  REQUIRE(error == "component property list is not an array of dictionaries");
  REQUIRE(!package::readComponentProperties(
      "<plist><array><dict/></array></plist>", list, error));
  REQUIRE(error.find("missing the RootRelativeBundlePath key") !=
          std::string::npos);

  package::ComponentProperties properties;
  properties.path = "Nothing.app";
  REQUIRE(!package::applyComponentProperties({properties}, tree, bundles, info,
                                             error));
  REQUIRE(error == "component path \"Nothing.app\" does not exist");
  properties.path = "App.app/Contents";
  REQUIRE(!package::applyComponentProperties({properties}, tree, bundles, info,
                                             error));
  REQUIRE(error ==
          "path \"App.app/Contents\" is not a valid bundle component");
}

TEST("an empty identifier and a way through a file give no bundle") {
  const std::string root = ut::tmpDir() + "/not-bundles";
  ut::removeAll(root);
  writeBundle(root + "/Empty.app/Contents/Info.plist", "");
  REQUIRE(ut::makeDirs(root + "/Through.app/Contents"));
  REQUIRE(ut::writeFile(root + "/Through.app/Contents/file", ""));
  writeBundle(root + "/Through.app/Contents/real.plist", "x.through");
  REQUIRE(ut::makeSymlink("file/../real.plist",
                          root + "/Through.app/Contents/Info.plist"));
  CHECK(find(collect(root)).empty());
}
