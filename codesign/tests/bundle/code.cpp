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

// Signing and checking bundles, with tests/scripts/csbundle.py as the
// independent reference.

#include "bundle/code.h"

#include <unistd.h>

#include "common/codesign/bundle/resources.h"
#include "common/codesign/bundle/verify.h"
#include "harness/bundles.h"
#include "harness/csverify.h"
#include "harness/program.h"
#include "test-framework/files.h"
#include "test-framework/test.h"
#include "common/base/util/file.h"

namespace {

bool signDeep(const std::string &path, std::string &error) {
  bundle::SignOptions options;
  options.deep = true;
  return bundle::signBundle(path, options, error);
}

} // unnamed namespace

TEST("a macOS app with nested code, signed with --deep") {
  const std::string app = harness::makeMacApp();
  std::string error;
  REQUIRE(signDeep(app, error));

  const std::string contents = app + "/Contents";
  const harness::BundleCheck check = harness::checkBundle(
      contents, contents + "/MacOS/App", contents + "/Info.plist");
  CHECK_EQ(check.errors, "");
  CHECK_EQ(check.files2, "Frameworks/Lib.framework,MacOS/helper,"
                         "PlugIns/Plugin.bundle,Resources/a.txt,"
                         "Resources/en.lproj/Localizable.strings,"
                         "Resources/link");
  // The rules of the format before rules2 do not omit .DS_Store.
  CHECK_EQ(check.files, "Resources/.DS_Store,Resources/a.txt,"
                        "Resources/en.lproj/Localizable.strings");

  const harness::SignatureCheck main = harness::checkSignature(
      contents + "/MacOS/App",
      {"--info", contents + "/Info.plist", "--resources",
       contents + "/_CodeSignature/CodeResources"});
  CHECK_EQ(main.get("0.cd0.identifier"), "com.example.app");
  CHECK_EQ(main.get("0.cd0.nspecial"), "3");

  // The nested code is signed, too, the framework in its version.
  CHECK(harness::checkSignature(contents + "/MacOS/helper").isValid());
  const std::string version = contents + "/Frameworks/Lib.framework/"
                                         "Versions/A";
  const harness::SignatureCheck lib = harness::checkSignature(
      version + "/Lib", {"--info", version + "/Resources/Info.plist",
                         "--resources",
                         version + "/_CodeSignature/CodeResources"});
  CHECK(lib.isValid());
  CHECK_EQ(lib.get("0.cd0.identifier"), "com.example.lib");
  CHECK(ut::pathExists(contents + "/Frameworks/Lib.framework/Versions/A/"
                                  "_CodeSignature/CodeResources"));
}

TEST("--deep signs nested code with all options") {
  // Apple's codesign on macOS 26 gives the nested code the identifier,
  // the requirements and the entitlements, which only the executables
  // take.
  const std::string app = harness::makeMacApp();
  bundle::SignOptions options;
  options.deep = true;
  options.sign.identifier = "com.example.forced";
  options.sign.hasEntitlements = true;
  options.sign.entitlements =
      "<plist><dict><key>get-task-allow</key><true/></dict></plist>";
  std::string error;
  REQUIRE(bundle::signBundle(app, options, error));

  const std::string contents = app + "/Contents";
  const harness::SignatureCheck helper =
      harness::checkSignature(contents + "/MacOS/helper");
  CHECK_EQ(helper.get("0.cd0.identifier"), "com.example.forced");
  CHECK_EQ(helper.get("0.slots"), "0,2,5,7,65536");

  const std::string lib = contents + "/Frameworks/Lib.framework/Versions/A/";
  const harness::SignatureCheck framework = harness::checkSignature(
      lib + "Lib", {"--info", lib + "Resources/Info.plist", "--resources",
                    lib + "_CodeSignature/CodeResources"});
  CHECK_EQ(framework.get("0.cd0.identifier"), "com.example.forced");
  CHECK_EQ(framework.get("0.slots"), "0,2,65536");
}

TEST("a shallow app") {
  const std::string app = harness::makeShallowApp();
  std::string error;
  REQUIRE(signDeep(app, error));
  const harness::BundleCheck check =
      harness::checkBundle(app, app + "/Mobile", app + "/Info.plist");
  CHECK_EQ(check.errors, "");
  // The rules of shallow bundles seal nested code as plain files, and
  // --deep leaves it unsigned, as Apple's codesign on macOS 26 does.
  const std::string framework =
      "Frameworks/Shallow.framework/Info.plist,"
      "Frameworks/Shallow.framework/Shallow";
  CHECK_EQ(check.files2, "Assets.car,Base.lproj/Main.strings," + framework);
  CHECK_EQ(check.files,
           "Assets.car,Base.lproj/Main.strings," + framework + ",Info.plist");
}

TEST("without --deep, nested code must be signed") {
  const std::string app = harness::makeMacApp();
  bundle::SignOptions options;
  std::string error;
  CHECK(!bundle::signBundle(app, options, error));
  CHECK_CONTAINS(error, "code object is not signed at all\nIn subcomponent: ");
  CHECK(!ut::pathExists(app + "/Contents/_CodeSignature/CodeResources"));
}

TEST("changed, added and missing resources") {
  const std::string app = harness::makeMacApp();
  std::string error;
  REQUIRE(signDeep(app, error));

  bundle::VerifyResult result;
  REQUIRE(bundle::verifyBundle(app, /*deep=*/true, std::string(),
                               verify::Options(), result, error));
  CHECK_EQ(result.code.status, verify::VALID);
  CHECK(result.problems.empty());

  const std::string resources =
      util::getRealPath(app) + "/Contents/Resources/";
  REQUIRE(ut::writeFile(app + "/Contents/Resources/a.txt", "changed\n"));
  REQUIRE(ut::writeFile(app + "/Contents/Resources/new.txt", "new\n"));
  REQUIRE(!unlink((app + "/Contents/Resources/en.lproj/"
                         "Localizable.strings").c_str()));
  result = bundle::VerifyResult();
  REQUIRE(bundle::verifyBundle(app, /*deep=*/false, std::string(),
                               verify::Options(), result, error));
  CHECK_EQ(result.problems,
           std::vector<std::string>({"file added: " + resources + "new.txt",
                                     "file modified: " + resources +
                                         "a.txt"}));
}

TEST("a changed nested framework is found") {
  const std::string app = harness::makeMacApp();
  std::string error;
  REQUIRE(signDeep(app, error));
  const std::string lib =
      app + "/Contents/Frameworks/Lib.framework/Versions/A/Lib";
  std::string data;
  REQUIRE(ut::readFile(lib, data));
  data[0x1000] ^= 1;
  REQUIRE(ut::writeFile(lib, data, 0755));
  REQUIRE(ut::writeFile(app + "/Contents/Resources/new.txt", "new\n"));

  bundle::VerifyResult result;
  REQUIRE(bundle::verifyBundle(app, /*deep=*/true, std::string(),
                               verify::Options(), result, error));
  CHECK(result.problems.empty());
  CHECK_EQ(result.code.status, verify::INVALID);
  CHECK_CONTAINS(result.subcomponent, "/Frameworks/Lib.framework");
  // As Apple's codesign, 'problems' tells only about the nested code.
  CHECK_EQ(result.ownProblems,
           std::vector<std::string>({"file added: " + util::getRealPath(app) +
                                     "/Contents/Resources/new.txt"}));
}

TEST("links to parts of macOS that this host does not have") {
  const struct {
    const char *target;
    bool strict;  // the result with strictSymlinks
    bool assumed; // and with assumeSystemFiles, too
  } cases[] = {
      {"/System/Library/osxcross-tools-test", false, true},
      {"/Library/osxcross-tools-test", false, true},
      {"/System/../osxcross-tools-test", false, false},
      {"/System/x/..", false, false},
      {"/opt/osxcross-tools-test", false, false},
      {"a.txt", true, true},
  };

  for (const auto &entry : cases) {
    ut::Context context(entry.target);
    const std::string app = harness::makeMacApp();
    std::string error;
    const std::string link = app + "/Contents/Resources/link";
    REQUIRE(!unlink(link.c_str()));
    REQUIRE(ut::makeSymlink(entry.target, link));
    REQUIRE(signDeep(app, error));

    for (bool assumed : {false, true}) {
      verify::Options options;
      options.strictSideband = true; // reads the attributes of the target
      options.strictSymlinks = true;
      options.assumeSystemFiles = assumed;
      bundle::VerifyResult result;
      CHECK_EQ(bundle::verifyBundle(app, /*deep=*/true, std::string(), options,
                                    result, error) &&
                   result.isValid(),
               assumed ? entry.assumed : entry.strict);
    }

    REQUIRE(util::removeTree(app));
  }
}

TEST("the resource rules") {
  const bundle::Rules mac = bundle::getDefaultRules(/*resources=*/"Resources/");
  CHECK_EQ(mac.rules2.size(), 13u);
  CHECK(bundle::matchRule(mac.rules2, "Info.plist")->omit);
  CHECK(bundle::matchRule(mac.rules2, "Resources/x/.DS_Store")->omit);
  CHECK(bundle::matchRule(mac.rules2, "MacOS/tool")->nested);
  CHECK(bundle::matchRule(mac.rules2, "Library/LoginItems/x.app")->nested);
  CHECK(bundle::matchRule(mac.rules2, "Resources/de.lproj/a")->optional);
  CHECK(!bundle::matchRule(mac.rules2, "Resources/Base.lproj/a")->optional);
  CHECK(bundle::matchRule(mac.rules2,
                          "Resources/de.lproj/locversion.plist")->omit);
  CHECK_EQ(bundle::matchRule(mac.rules2, "x.dSYM/a")->weight, 11.0);
  CHECK(bundle::matchRule(mac.rules, "Other/a") == nullptr);

  const bundle::Rules shallow = bundle::getDefaultRules(/*resources=*/"");
  CHECK_EQ(shallow.rules2.size(), 10u);
  CHECK(!bundle::matchRule(shallow.rules2, "Frameworks/x")->nested);
  CHECK(bundle::matchRule(shallow.rules, "Frameworks/x") != nullptr);
}

TEST("nested code with an explicit designated requirement") {
  const std::string app = harness::makeMacApp();
  const std::string contents = app + "/Contents";
  ut::RunResult result = harness::runCodesign(
      {"-s", "-", "-r=designated => identifier \"com.example.lib\"",
       contents + "/Frameworks/Lib.framework"});
  REQUIRE(result.exitCode == 0);

  for (const char *code : {"/MacOS/helper", "/PlugIns/Plugin.bundle"})
    REQUIRE(harness::runCodesign({"-s", "-", contents + code}).exitCode == 0);

  result = harness::runCodesign({"-s", "-", app});
  CHECK_EQ(result.exitCode, 0);
  CHECK_EQ(result.err, "");

  std::string resources;
  REQUIRE(ut::readFile(contents + "/_CodeSignature/CodeResources",
                       resources));
  CHECK_CONTAINS(resources, "<string>identifier \"com.example.lib\""
                            "</string>");
  CHECK_EQ(harness::checkBundle(contents, contents + "/MacOS/App",
                                contents + "/Info.plist")
               .errors,
           "");
  CHECK_EQ(harness::runCodesign({"-v", "--deep", app}).exitCode, 0);
}

TEST("embedded.provisionprofile is sealed as a file") {
  const std::string shallow = harness::makeShallowApp();
  const std::string mac = harness::makeMacApp();
  REQUIRE(ut::writeFile(shallow + "/embedded.mobileprovision", "profile"));
  REQUIRE(ut::writeFile(shallow + "/embedded.provisionprofile", "profile"));
  REQUIRE(ut::writeFile(mac + "/Contents/embedded.provisionprofile",
                        "profile"));
  std::string error;
  REQUIRE(signDeep(shallow, error));
  REQUIRE(signDeep(mac, error));

  CHECK_CONTAINS(harness::checkBundle(shallow, shallow + "/Mobile",
                                      shallow + "/Info.plist")
                     .files2,
                 "embedded.mobileprovision,embedded.provisionprofile");
  const std::string contents = mac + "/Contents";
  CHECK_CONTAINS(harness::checkBundle(contents, contents + "/MacOS/App",
                                      contents + "/Info.plist")
                     .files2,
                 ",embedded.provisionprofile");
}

TEST("a universal helper is sealed with both architectures") {
  const std::string app = harness::makeMacApp();
  const std::string helper = app + "/Contents/MacOS/helper";
  const std::string seal = app + "/Contents/_CodeSignature/CodeResources";
  const std::string fat = harness::copyMachO("universal", "fat");
  REQUIRE(rename(fat.c_str(), helper.c_str()) == 0);
  std::string error;
  REQUIRE(signDeep(app, error));
  std::string contents;
  REQUIRE(ut::readFile(seal, contents));
  CHECK_CONTAINS(contents, " or cdhash H");
  const auto original = contents;
  REQUIRE(harness::runCodesign({"-fs", "-", app}).exitCode == 0);
  REQUIRE(ut::readFile(seal, contents));
  CHECK(contents == original);
  CHECK_EQ(harness::runCodesign({"-v", "--deep", app}).exitCode, 0);
}
