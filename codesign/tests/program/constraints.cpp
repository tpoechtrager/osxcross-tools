/***********************************************************************
 *  OSXCross codesign                                                  *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see codesign/COPYING.                       *
 ***********************************************************************/

#include "common/base/util/bytes.h"
#include "harness/program.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

const std::string Launch =
    "<dict><key>launch-type</key><integer>1</integer></dict>";
const std::string Library =
    "<dict><key>cdhash</key><data>eHg=</data></dict>";

} // unnamed namespace

TEST("launch and library constraints match macOS 26 and are sealed") {
  const std::string path = harness::copyMachO("arm64-exe");
  const std::string launch = ut::tmpDir() + "/launch.plist";
  const std::string library = ut::tmpDir() + "/library.plist";
  REQUIRE(ut::writeFile(launch, Launch));
  REQUIRE(ut::writeFile(library, Library));
  REQUIRE(harness::runCodesign(
              {"-s", "-", "--enforce-constraint-validity",
               "--launch-constraint-self", launch,
               "--launch-constraint-parent", launch,
               "--launch-constraint-responsible", launch,
               "--library-constraint", library, path}).exitCode == 0);
  CHECK_EQ(harness::runCodesign({"-v", path}).exitCode, 0);
  const auto display = harness::runCodesign({"-dvvv", path});
  CHECK_CONTAINS(display.err, "Has Self Launch Constraints");
  CHECK_CONTAINS(display.err, "Has Parent Launch Constraints");
  CHECK_CONTAINS(display.err, "Has Responsible Launch Constraints");
  CHECK_CONTAINS(display.err, "Has Library Load Constraints");

  // Slot 8 of /usr/libexec/xpcproxy and the cdhash blob produced by
  // Apple's codesign on macOS 26 (25A5279m).
  const std::string expected[] = {
      "fade81810000004c7042020101b03d30090c046363617402010030090c04636f6d70"
      "020101301a0c0472657173b01230100c0b6c61756e63682d747970650201013009"
      "0c0476657273020101",
      "fade818100000048703e020101b03930090c046363617402010030090c04636f6d70"
      "02010130160c0472657173b00e300c0c066364686173680402787830090c047665"
      "7273020101"};
  std::string data;
  REQUIRE(ut::readFile(path, data));

  for (const std::string &hex : expected) {
    util::Bytes blob;
    REQUIRE(util::fromHex(hex, blob));
    const size_t offset = data.find(util::toString(blob));
    REQUIRE(offset != std::string::npos);
    std::string changed = data;
    changed[offset + blob.size() - 1] ^= 1;
    REQUIRE(ut::writeFile(path, changed));
    CHECK_EQ(harness::runCodesign({"-v", path}).exitCode, 1);
  }

  REQUIRE(ut::writeFile(path, data));
  REQUIRE(harness::runCodesign(
              {"-fs", "-", "--preserve-metadata=launch-constraints,"
               "library-constraints", path}).exitCode == 0);
  CHECK_CONTAINS(harness::runCodesign({"-dvvv", path}).err,
                 "Has Responsible Launch Constraints");
  REQUIRE(harness::runCodesign(
              {"-fs", "-", "--preserve-metadata=launch-constraints,"
               "library-constraints", "--launch-constraint-self", launch,
               path}).exitCode == 0);
  const auto replaced = harness::runCodesign({"-dvvv", path});
  CHECK(replaced.err.find("Parent Launch") == std::string::npos);
  CHECK_CONTAINS(replaced.err, "Has Library Load Constraints");
  CHECK_EQ(harness::runCodesign({"-v", path}).exitCode, 0);
}

TEST("constraint validation distinguishes warnings from signing errors") {
  const std::string path = harness::copyMachO("arm64-exe");
  const std::string file = ut::tmpDir() + "/constraint";
  REQUIRE(ut::writeFile(file, Launch));
  CHECK_EQ(harness::runCodesign({"--validate-constraint", file}).err, "");
  CHECK_EQ(harness::runCodesign({"-s", "-", "--library-constraint", file,
                                 "--enforce-constraint-validity", path})
               .exitCode, 1);
  REQUIRE(ut::writeFile(file, "<dict><key>future</key><true/></dict>"));
  const auto result = harness::runCodesign({"--validate-constraint", file});
  CHECK_EQ(result.exitCode, 0);
  CHECK_CONTAINS(result.err, "Constraint validation failed");
  const auto warning = harness::runCodesign(
      {"-s", "-", "--launch-constraint-self", file, path});
  CHECK_EQ(warning.exitCode, 0);
  CHECK_CONTAINS(warning.err, "warning:");
  REQUIRE(ut::writeFile(file, "<dict><key>$optional</key><dict>"
                              "<key>future</key><true/></dict></dict>"));
  CHECK_CONTAINS(harness::runCodesign({"-v", "--validate-constraint", file})
                     .err, "Constraint validated successfully");
  REQUIRE(ut::writeFile(file, "<array/>"));
  CHECK_EQ(harness::runCodesign({"--validate-constraint", file}).exitCode, 1);
}

TEST("nested facts, comparisons and entitlements queries on macOS 26") {
  const std::string file = ut::tmpDir() + "/constraint";
  const char *valid[] = {
      "<key>$or-array</key><array><array><string>$and</string><dict>"
      "<key>team-identifier</key><dict><key>$in</key><array>"
      "<string>ABC</string></array></dict><key>validation-category</key>"
      "<dict><key>$gte</key><integer>1</integer></dict></dict></array>"
      "</array>",
      "<key>entitlements</key><dict><key>$query</key><array><array>"
      "<integer>1</integer><string>key</string></array><array>"
      "<integer>5</integer><true/></array></array></dict>",
      ("<key>is-main-binary</key><true/><key>is-init-proc</key><integer>0"
      "</integer><key>platform-identifier</key><integer>1</integer>")};
  const char *invalid[] = {
      "<key>$or-array</key><array><dict/></array>",
      "<key>team-identifier</key><dict><key>$in</key><array>"
      "<integer>1</integer></array></dict>",
      "<key>entitlements</key><dict><key>$query</key><array><array>"
      "<integer>1</integer></array></array></dict>",
      "<key>$optional</key><dict><key>a</key><true/><key>b</key>"
      "<false/></dict>",
      "<key>launch-type</key><string>1</string>"};

  for (const char *entry : valid) {
    REQUIRE(ut::writeFile(file, std::string("<dict>") + entry + "</dict>"));
    CHECK_CONTAINS(harness::runCodesign({"-v", "--validate-constraint", file})
                       .err, "Constraint validated successfully");
  }

  for (const char *entry : invalid) {
    REQUIRE(ut::writeFile(file, std::string("<dict>") + entry + "</dict>"));
    CHECK_CONTAINS(harness::runCodesign({"--validate-constraint", file}).err,
                   "Constraint validation failed");
  }
}

TEST("resource bundles store constraint files next to CodeResources") {
  const std::string bundle = ut::tmpDir() + "/B.bundle";
  const std::string file = ut::tmpDir() + "/library";
  REQUIRE(ut::writeFile(bundle + "/Contents/Info.plist",
                        "<dict><key>CFBundleIdentifier</key>"
                        "<string>org.example.test</string></dict>"));
  REQUIRE(ut::writeFile(file, Library));
  REQUIRE(harness::runCodesign({"-s", "-", "--library-constraint", file,
                                bundle}).exitCode == 0);
  std::string data;
  REQUIRE(ut::readFile(bundle + "/Contents/_CodeSignature/LibraryConstraint",
                       data));
  CHECK_EQ(harness::runCodesign({"-v", bundle}).exitCode, 0);
  CHECK_EQ(harness::runCodesign({"--remove-signature", bundle}).exitCode, 0);
  CHECK(!ut::readFile(bundle + "/Contents/_CodeSignature/LibraryConstraint",
                      data));
}
