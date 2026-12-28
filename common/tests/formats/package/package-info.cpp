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

#include "common/formats/package/package-info.h"

#include "test-framework/test.h"

namespace {

#define HEAD                                                                  \
  "<?xml version=\"1.0\" encoding=\"utf-8\"?>\n"                              \
  "<pkg-info overwrite-permissions=\"true\" relocatable=\"false\" "            \
  "identifier=\"org.example.t\" postinstall-action=\"none\" version=\"0\" "    \
  "format-version=\"2\" generator-version=\"InstallCmds-883 (26C91)\" "        \
  "auth=\"root\">\n"                                                          \
  "    <payload numberOfFiles=\"42\" installKBytes=\"127\"/>\n"

// PackageInfo of pkgbuild of macOS 27 with a component property list.
const char *const WithScripts =
    HEAD
    "    <bundle path=\"./Applications/Test.app\" id=\"org.example.test\" "
    "CFBundleShortVersionString=\"2.5\" CFBundleVersion=\"77\"/>\n"
    "    <bundle-version/>\n"
    "    <upgrade-bundle/>\n"
    "    <update-bundle>\n"
    "        <bundle id=\"org.example.test\"/>\n"
    "    </update-bundle>\n"
    "    <atomic-update-bundle/>\n"
    "    <strict-identifier/>\n"
    "    <relocate>\n"
    "        <bundle id=\"org.example.test\"/>\n"
    "    </relocate>\n"
    "    <previous-bundle-name>\n"
    "        <bundle id=\"org.example.test\" name=\"Old.app\"/>\n"
    "        <bundle id=\"org.example.test\" name=\"Older.app\"/>\n"
    "    </previous-bundle-name>\n"
    "    <scripts>\n"
    "        <preinstall file=\"./bpre\" component-id=\"org.example.test\" "
    "timeout=\"42\"/>\n"
    "        <preinstall file=\"./preinstall\" timeout=\"600\"/>\n"
    "        <postinstall file=\"./bpost\" component-id=\"org.example.test\" "
    "timeout=\"42\"/>\n"
    "        <postinstall file=\"./postinstall\" timeout=\"600\"/>\n"
    "    </scripts>\n"
    "</pkg-info>";

std::vector<uint8_t> bytes(const std::string &text) {
  return std::vector<uint8_t>(text.begin(), text.end());
}

} // unnamed namespace

TEST("PackageInfo is read and written as Apple's pkgbuild writes it") {
  package::PackageInfo info;
  std::string error;
  REQUIRE(package::readPackageInfo(bytes(WithScripts), info, error));
  CHECK_EQ(info.identifier, "org.example.t");
  CHECK_EQ(info.numberOfFiles, 42u);
  CHECK_EQ(info.installKBytes, 127u);
  CHECK(!info.hasInstallLocation);
  REQUIRE(info.bundles.size() == 1);
  CHECK_EQ(info.bundles[0].shortVersion.text, "2.5");
  CHECK_EQ(info.previousBundleNames[1].name, "Older.app");
  CHECK_EQ(info.preinstall[0].componentId, "org.example.test");
  CHECK_EQ(info.postinstall[1].file, "./postinstall");

  std::string written;
  REQUIRE(package::writePackageInfo(info, written, error));
  CHECK_EQ(written, std::string(WithScripts));
}

TEST("PackageInfo without payload has no <payload>") {
  package::PackageInfo info;
  info.identifier = "a&b";
  info.version = "1";
  info.generatorVersion = "test";
  info.hasInstallLocation = true;
  info.minimumSystemVersion = "12.0";
  std::string written, error;
  REQUIRE(package::writePackageInfo(info, written, error));
  CHECK(written.find("<payload") == std::string::npos);
  CHECK_CONTAINS(written, "identifier=\"a&amp;b\"");
  CHECK_CONTAINS(written,
                 "install-location=\"\" auth=\"root\" "
                 "minimumSystemVersion=\"12.0\">");
  CHECK_CONTAINS(written, "    <relocate/>\n</pkg-info>");
  package::PackageInfo read;
  REQUIRE(package::readPackageInfo(bytes(written), read, error));
  CHECK(!read.hasPayload);
  CHECK(read.hasInstallLocation);
  CHECK_EQ(read.identifier, "a&b");

  info.identifier = "a\x01";
  CHECK(!package::writePackageInfo(info, written, error));
  info.identifier = "a\xff";
  CHECK(!package::writePackageInfo(info, written, error));
  CHECK_EQ(error, "a value of the PackageInfo is not UTF-8 text");
}

TEST("a large package without payload has a <payload> without sizes") {
  package::PackageInfo info;
  info.identifier = "a";
  info.version = "1";
  info.contentType = "in-app";
  info.largeSegmented = true;
  std::string written, error;
  REQUIRE(package::writePackageInfo(info, written, error));
  CHECK_CONTAINS(written, "content-type=\"in-app\" auth=\"root\"");
  CHECK_CONTAINS(written, "<payload large-segmented=\"true\"/>");
  package::PackageInfo read;
  REQUIRE(package::readPackageInfo(bytes(written), read, error));
  CHECK(read.largeSegmented);
  CHECK(!read.hasPayload);
  CHECK_EQ(read.contentType, "in-app");
}

TEST("a document that is no PackageInfo is refused") {
  package::PackageInfo info;
  std::string error;

  for (const char *document :
       {"", "<xar/>", "<pkg-info><payload numberOfFiles=\"1\"/></pkg-info>",
        "<pkg-info><payload numberOfFiles=\"-1\" installKBytes=\"0\"/>"
        "</pkg-info>"})
    CHECK(!package::readPackageInfo(bytes(document), info, error));

  CHECK(package::readPackageInfo(bytes("<pkg-info/>"), info, error));
}

TEST("a PackageInfo that cannot be read again is not written") {
  package::PackageInfo info;
  info.identifier = std::string(package::MaxPackageInfoSize, 'a');
  std::string document, error;
  CHECK(!package::writePackageInfo(info, document, error));
  CHECK_CONTAINS(error, "would have more than");
}
