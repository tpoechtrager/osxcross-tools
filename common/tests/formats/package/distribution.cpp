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

#include "common/formats/package/distribution.h"

#include "test-framework/test.h"

// The documents are what productbuild of macOS 27 writes.

namespace {

const char *const Synthesized =
    "<?xml version=\"1.0\" encoding=\"utf-8\"?>\n"
    "<installer-gui-script minSpecVersion=\"1\">\n"
    "    <pkg-ref id=\"org.example.a\"/>\n"
    "    <options customize=\"never\" require-scripts=\"false\" "
    "hostArchitectures=\"x86_64,arm64\"/>\n"
    "    <choices-outline>\n"
    "        <line choice=\"default\">\n"
    "            <line choice=\"org.example.a\"/>\n"
    "        </line>\n"
    "    </choices-outline>\n"
    "    <choice id=\"default\"/>\n"
    "    <choice id=\"org.example.a\" visible=\"false\">\n"
    "        <pkg-ref id=\"org.example.a\"/>\n"
    "    </choice>\n"
    "    <pkg-ref id=\"org.example.a\" version=\"1.0\" "
    "onConclusion=\"none\">a.pkg</pkg-ref>\n"
    "</installer-gui-script>";

const char *const WithRequirements =
    "<?xml version=\"1.0\" encoding=\"utf-8\"?>\n"
    "<installer-gui-script minSpecVersion=\"2\">\n"
    "    <pkg-ref id=\"org.example.a\"/>\n"
    "    <options customize=\"never\" require-scripts=\"false\" "
    "hostArchitectures=\"arm64\"/>\n"
    "    <domains enable_localSystem=\"true\" enable_anywhere=\"true\" "
    "enable_currentUserHome=\"true\"/>\n"
    "    <volume-check>\n"
    "        <allowed-os-versions>\n"
    "            <os-version min=\"11.0\"/>\n"
    "        </allowed-os-versions>\n"
    "        <required-bundles all=\"false\">\n"
    "            <bundle CFBundleShortVersionString=\"2.0\" "
    "id=\"org.example.host\" path=\"/Applications/Host.app\" "
    "search=\"true\"/>\n"
    "        </required-bundles>\n"
    "    </volume-check>\n"
    "    <installation-check>\n"
    "        <ram min-gb=\"4.00\"/>\n"
    "    </installation-check>\n"
    "    <choices-outline>\n"
    "        <line choice=\"default\">\n"
    "            <line choice=\"org.example.a\"/>\n"
    "        </line>\n"
    "    </choices-outline>\n"
    "    <choice id=\"default\"/>\n"
    "    <choice id=\"org.example.a\" visible=\"false\">\n"
    "        <pkg-ref id=\"org.example.a\"/>\n"
    "    </choice>\n"
    "    <pkg-ref id=\"org.example.a\" version=\"1.0\" "
    "onConclusion=\"none\">a.pkg</pkg-ref>\n"
    "</installer-gui-script>";

const char *const FromComponents =
    "<?xml version=\"1.0\" encoding=\"utf-8\"?>\n"
    "<installer-gui-script minSpecVersion=\"2\">\n"
    "    <pkg-ref id=\"org.example.test\">\n"
    "        <bundle-version>\n"
    "            <bundle CFBundleShortVersionString=\"2.5\" "
    "CFBundleVersion=\"77\" id=\"org.example.test\" path=\"Test.app\"/>\n"
    "        </bundle-version>\n"
    "    </pkg-ref>\n"
    "    <pkg-ref id=\"org.example.other\">\n"
    "        <bundle-version>\n"
    "            <bundle CFBundleShortVersionString=\"4\" "
    "CFBundleVersion=\"5\" id=\"org.example.other\" path=\"Other.bundle\"/>\n"
    "        </bundle-version>\n"
    "    </pkg-ref>\n"
    "    <product id=\"org.example.test\" version=\"2.5\"/>\n"
    "    <title>Test</title>\n"
    "    <options customize=\"never\" require-scripts=\"false\" "
    "hostArchitectures=\"arm64,x86_64\"/>\n"
    "    <volume-check>\n"
    "        <allowed-os-versions>\n"
    "            <os-version min=\"11.0\"/>\n"
    "        </allowed-os-versions>\n"
    "    </volume-check>\n"
    "    <choices-outline>\n"
    "        <line choice=\"default\">\n"
    "            <line choice=\"org.example.test\"/>\n"
    "            <line choice=\"org.example.other\"/>\n"
    "        </line>\n"
    "    </choices-outline>\n"
    "    <choice id=\"default\" title=\"Test\" versStr=\"2.5\"/>\n"
    "    <choice id=\"org.example.test\" title=\"Test\" visible=\"false\" "
    "customLocation=\"/Applications\">\n"
    "        <pkg-ref id=\"org.example.test\"/>\n"
    "    </choice>\n"
    "    <pkg-ref id=\"org.example.test\" version=\"2.5.0\" "
    "onConclusion=\"none\" installKBytes=\"112\" "
    "updateKBytes=\"0\">#org.example.test.pkg</pkg-ref>\n"
    "    <choice id=\"org.example.other\" title=\"Other\" visible=\"false\" "
    "customLocation=\"/Library/Other\">\n"
    "        <pkg-ref id=\"org.example.other\"/>\n"
    "    </choice>\n"
    "    <pkg-ref id=\"org.example.other\" version=\"4.0.0\" "
    "onConclusion=\"none\" installKBytes=\"0\" "
    "updateKBytes=\"0\">#org.example.other.pkg</pkg-ref>\n"
    "</installer-gui-script>";

package::DistributionPackage makePackage(const std::string &identifier,
                                         const std::string &version,
                                         const std::string &file) {
  package::DistributionPackage package;
  package.identifier = identifier;
  package.version = version;
  package.file = file;
  return package;
}

package::PlistString text(const std::string &value) {
  return package::PlistString(value);
}

std::string write(const package::DistributionSettings &settings) {
  std::string document, error;
  std::vector<std::string> duplicates;
  REQUIRE(package::writeDistribution(settings, document, duplicates, error));
  return document;
}

} // unnamed namespace

TEST("a synthesized Distribution is that of productbuild") {
  package::DistributionSettings settings;
  settings.packages.push_back(makePackage("org.example.a", "1.0", "a.pkg"));
  CHECK_EQ(write(settings), Synthesized);
}

TEST("requirements go into the checks of the Distribution") {
  package::DistributionSettings settings;
  settings.packages.push_back(makePackage("org.example.a", "1.0", "a.pkg"));
  settings.requirements.architectures = {"arm64"};
  settings.requirements.home = true;
  settings.requirements.ram = "4.00";
  settings.requirements.allBundles = false;
  package::RequiredBundle bundle;
  bundle.id = "org.example.host";
  bundle.path = text("/Applications/Host.app");
  bundle.shortVersion = text("2.0");
  bundle.search = true;
  settings.requirements.bundles.push_back(bundle);
  settings.os.ranges.push_back({"11.0", ""});
  CHECK_EQ(write(settings), WithRequirements);
}

TEST("a product of components has their bundles, title and sizes") {
  package::DistributionSettings settings;
  settings.fromComponent = true;
  settings.title = "Test";
  settings.componentVersion = "2.5";
  settings.productId = "org.example.test";
  settings.productVersion = "2.5";
  settings.architectures = {"arm64", "x86_64"};
  settings.os.ranges.push_back({"11.0", ""});

  package::DistributionPackage app =
      makePackage("org.example.test", "2.5.0", "org.example.test.pkg");
  app.title = "Test";
  app.location = "/Applications";
  app.hasContents = true;
  app.installKBytes = 112;
  app.bundles.push_back(
      {"./Test.app", "org.example.test", text("2.5"), text("77")});
  settings.packages.push_back(app);

  package::DistributionPackage other =
      makePackage("org.example.other", "4.0.0", "org.example.other.pkg");
  other.title = "Other";
  other.location = "/Library/Other";
  other.hasContents = true;
  other.bundles.push_back(
      {"./Other.bundle", "org.example.other", text("4"), text("5")});
  settings.packages.push_back(other);

  // arm64 comes first for components.
  CHECK_EQ(write(settings), FromComponents);
}

TEST("graphics requirements alone put the volume check last") {
  package::DistributionSettings settings;
  settings.packages.push_back(makePackage("org.example.a", "1.0", "a.pkg"));
  settings.requirements.metalDevice = "isHeadless == 0";
  settings.os.ranges.push_back({"10.14.4", ""});
  settings.os.fromFloorsOnly = true;
  const std::string document = write(settings);
  CHECK(document.find("<installation-check>") <
        document.find("<choices-outline>"));
  CHECK(document.find("</pkg-ref>\n    <volume-check>") != std::string::npos);
  CHECK(document.find("<required-metal-device><![CDATA[isHeadless == 0]]>") !=
        std::string::npos);
}

TEST("ui, options of the product and packages with one identifier") {
  package::DistributionSettings settings;
  settings.ui = "Installer";
  settings.productVersion = "3";
  settings.packages.push_back(makePackage("org.example.a", "1.0", "a b.pkg"));
  settings.packages.push_back(makePackage("org.example.a", "1.0", "a b.pkg"));
  std::string document, error;
  std::vector<std::string> duplicates;
  REQUIRE(package::writeDistribution(settings, document, duplicates, error));
  CHECK_EQ(duplicates.size(), 1u);
  CHECK(document.find("<choices-outline ui=\"Installer\">") !=
        std::string::npos);
  CHECK(document.find("<line choice=\"Installer-org.example.a-1\"/>") !=
        std::string::npos);
  CHECK(document.find(">a%20b.pkg</pkg-ref>") != std::string::npos);
  // A synthesized Distribution does not name the package behind a new id.
  CHECK(document.find("packageIdentifier") == std::string::npos);
  CHECK(document.find("    <product version=\"3\"/>\n</installer-gui") !=
        std::string::npos);
}

TEST("a package cannot take the id of the choice that holds the others") {
  package::DistributionSettings settings;
  settings.packages.push_back(makePackage("default", "1.0", "a.pkg"));
  std::string document, error;
  std::vector<std::string> duplicates;
  REQUIRE(package::writeDistribution(settings, document, duplicates, error));
  CHECK(duplicates.empty());
  CHECK_CONTAINS(document, "<line choice=\"default-1\"/>");
  CHECK_CONTAINS(document, "<choice id=\"default-1\"");
}
