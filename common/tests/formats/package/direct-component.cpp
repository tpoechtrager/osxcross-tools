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

#include "common/formats/package/direct-component.h"

#include <string>
#include <vector>

#include "common/base/macho/macho.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

void put32(std::string &text, uint32_t value, bool bigEndian) {
  for (int i = 0; i < 4; ++i)
    text += static_cast<char>(value >> (bigEndian ? 24 - 8 * i : 8 * i));
}

// A universal file of these two processor types, with nothing in its slices.
std::string makeUniversal(uint32_t first, uint32_t second) {
  std::string file;
  put32(file, 0xcafebabe, true);
  put32(file, 2, true);
  const uint32_t archs[2][4] = {{first, 3, 64, 100}, {second, 0, 164, 100}};

  for (const auto &arch : archs) {
    for (uint32_t value : arch)
      put32(file, value, true);

    put32(file, 2, true);
  }

  file.resize(264);
  return file;
}

// A bundle whose Info.plist has these strings.
std::string makeBundle(const std::string &name,
                       const std::vector<std::string> &strings) {
  const std::string path = ut::tmpDir() + "/direct/" + name;
  ut::removeAll(path);
  REQUIRE(ut::makeDirs(path + "/Contents/MacOS"));
  std::string plist = "<plist version=\"1.0\"><dict>";

  for (size_t i = 0; i + 1 < strings.size(); i += 2)
    plist += "<key>" + strings[i] + "</key><string>" + strings[i + 1] +
             "</string>";

  REQUIRE(ut::writeFile(path + "/Contents/Info.plist",
                        plist + "</dict></plist>"));
  return path;
}

std::vector<std::string> paths(const package::PackageInfo &info) {
  std::vector<std::string> list;

  for (const package::BundleRecord &bundle : info.bundles)
    list.push_back(bundle.path);

  return list;
}

} // unnamed namespace

TEST("a component is installed where it is, and gives its values") {
  const std::string path = makeBundle(
      "A.app", {"CFBundleIdentifier", "org.example.a",
                "CFBundleShortVersionString", "2.5", "CFBundleName", "Name",
                "CFBundleDisplayName", "Shown", "CFBundleExecutable", "x",
                "LSMinimumSystemVersion", "12.0"});
  REQUIRE(ut::writeFile(path + "/Contents/MacOS/x",
                        makeUniversal(macho::CPUTypeX8664,
                                      macho::CPUTypeARM64)));
  package::DirectComponent component;
  std::string error;
  REQUIRE(package::readDirectComponent(path, component, error) ==
          package::DIRECT_OK);
  const package::PackageInfo &info = component.settings.info;
  CHECK_EQ(info.identifier, std::string("org.example.a"));
  CHECK_EQ(info.version, std::string("2.5.0"));
  CHECK(info.hasInstallLocation);
  CHECK(info.preserveXattr);
  CHECK(info.relocate.empty());
  CHECK_EQ(info.upgradeBundle.size(), static_cast<size_t>(1));
  CHECK_EQ(info.strictIdentifier.size(), static_cast<size_t>(1));
  CHECK(paths(info) == std::vector<std::string>(1, "./A.app"));
  CHECK(component.settings.payload == &component.tree);
  CHECK_EQ(component.shortVersion.text, std::string("2.5"));
  CHECK_EQ(component.title, std::string("Shown"));
  CHECK_EQ(component.minimumSystemVersion, std::string("12.0"));
  const std::vector<std::string> expected = {"arm64", "x86_64"};
  CHECK(component.architectures == expected);
}

TEST("a component without version, name and program") {
  const std::string path =
      makeBundle("B.app", {"CFBundleIdentifier", "org.example.b",
                           "CFBundleExecutable", "x"});
  REQUIRE(ut::writeFile(path + "/Contents/MacOS/x", "#!/bin/sh\n"));
  package::DirectComponent component;
  std::string error;
  REQUIRE(package::readDirectComponent(path, component, error) ==
          package::DIRECT_OK);
  CHECK_EQ(component.settings.info.version, std::string("0"));
  CHECK(!component.shortVersion.present);
  CHECK(component.title.empty());
  CHECK(component.architectures.empty());
}

TEST("a folder without an identifier is not a bundle") {
  const std::string path = makeBundle("C.app", {"CFBundleName", "C"});
  package::DirectComponent component;
  std::string error;
  CHECK(package::readDirectComponent(path, component, error) ==
        package::DIRECT_NOT_A_BUNDLE);
  CHECK(error.empty());
}

TEST("a root has its name as identifier and keeps every file") {
  const std::string root = ut::tmpDir() + "/direct/root";
  ut::removeAll(root);
  REQUIRE(ut::makeDirs(root + "/Applications/R.app/Contents"));
  REQUIRE(ut::writeFile(
      root + "/Applications/R.app/Contents/Info.plist",
      "<plist version=\"1.0\"><dict><key>CFBundleIdentifier</key>"
      "<string>org.example.r</string></dict></plist>"));
  REQUIRE(ut::writeFile(root + "/.DS_Store", "x"));
  package::DirectComponent component;
  std::string error;
  REQUIRE(package::readDirectRoot(root + "/", component, error));
  const package::PackageInfo &info = component.settings.info;
  CHECK_EQ(info.identifier, std::string("root"));
  CHECK_EQ(info.version, std::string("0"));
  CHECK(!info.hasInstallLocation);
  CHECK(!info.preserveXattr);
  CHECK(info.relocate.empty());
  CHECK(paths(info) ==
        std::vector<std::string>(1, "./Applications/R.app"));
  bool hidden = false;

  for (const package::Entry &entry : component.tree.entries)
    hidden = hidden || entry.info.path == ".DS_Store";

  CHECK(hidden);
}
