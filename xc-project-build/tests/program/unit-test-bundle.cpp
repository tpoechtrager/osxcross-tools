/***********************************************************************
 *  OSXCross xc-project-build                                          *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see xc-project-build/COPYING.               *
 ***********************************************************************/

// Unit test bundles. The expected command lines and settings are those of
// Xcode 27.3 for tests/projects/unit-tests.

#include <string>
#include <vector>

#include "harness/program.h"
#include "common/base/plist/plist.h"
#include "common/base/util/file.h"
#include "common/base/util/text.h"
#include "harness/sdk.h"
#include "harness/toolchain.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

ut::RunResult runIn(const std::vector<std::string> &args) {
  const std::string bin = harness::makeFakeSDKs();
  return harness::runProgram(args, harness::projectDir("unit-tests"),
                             {"PATH=" + bin + ":/usr/bin:/bin"});
}

// A directory with a XCTest.framework, as it is named with
// FRAMEWORK_SEARCH_PATHS.
std::string makeFramework() {
  const std::string dir = ut::tmpDir() + "/xctest";
  REQUIRE(ut::writeFile(dir + "/XCTest.framework/XCTest", ""));
  return dir;
}

size_t findStep(const std::string &out, const std::string &step) {
  return out.find("\n" + step);
}

} // unnamed namespace

TEST("a test bundle without XCTest is an error before the build") {
  const ut::RunResult result = runIn({"-alltargets", "ARCHS=arm64"});
  CHECK_EQ(result.exitCode, 65);
  CHECK_CONTAINS(result.out,
                 "error: a unit test bundle needs XCTest.framework, which is "
                 "not in the SDK; add the directory that has it to "
                 "FRAMEWORK_SEARCH_PATHS (in target 'LogicTests' from project "
                 "'unit-tests')\n");
  CHECK(!ut::pathExists(harness::projectDir("unit-tests") + "/build"));
}

TEST("-dry-run links a test bundle into its host app as Xcode") {
  const ut::RunResult result =
      runIn({"-dry-run", "-alltargets", "ARCHS=arm64",
             "FRAMEWORK_SEARCH_PATHS=" + makeFramework()});
  CHECK_EQ(result.exitCode, 0);
  CHECK_NOT_CONTAINS(result.out, "error:");
  const std::string build =
      harness::projectDir("unit-tests") + "/build/Release";
  const std::string bundle =
      build + "/Host.app/Contents/PlugIns/HostTests.xctest";
  CHECK_CONTAINS(result.out,
                 " -bundle_loader " + build + "/Host.app/Contents/MacOS/Host ");
  CHECK_CONTAINS(result.out,
                 " -Xlinker -rpath -Xlinker @loader_path/../Frameworks "
                 "-Xlinker -rpath -Xlinker @executable_path/../Frameworks ");
  CHECK_CONTAINS(result.out, " -Xlinker -needed_framework -Xlinker XCTest "
                             "-framework XCTest ");

  // The host is signed again, with the bundle inside.
  const size_t test = findStep(result.out, "CodeSign " + bundle + " ");
  const size_t host = result.out.rfind("\nCodeSign " + build + "/Host.app ");
  REQUIRE(test != std::string::npos);
  REQUIRE(host != std::string::npos);
  CHECK(test < host);
}

TEST("-dry-run of a test bundle for iOS") {
  const ut::RunResult result = runIn(
      {"-dry-run", "-alltargets", "-sdk", "iphoneos", "CODE_SIGNING_ALLOWED=NO",
       "FRAMEWORK_SEARCH_PATHS=" + makeFramework()});
  CHECK_EQ(result.exitCode, 0);
  const std::string build =
      harness::projectDir("unit-tests") + "/build/Release-iphoneos";
  CHECK_CONTAINS(result.out, " -bundle_loader " + build + "/Host.app/Host ");
  CHECK_CONTAINS(result.out, "/Host.app/PlugIns/HostTests.xctest/HostTests ");
  CHECK_CONTAINS(result.out, " -Xlinker -rpath -Xlinker @executable_path/"
                             "Frameworks ");
}

TEST("-showBuildSettings of a test bundle") {
  const ut::RunResult result = runIn({"-showBuildSettings", "-alltargets"});
  CHECK_EQ(result.exitCode, 0);
  const std::string build =
      harness::projectDir("unit-tests") + "/build/Release";

  for (const std::string &line :
       {std::string(
            "    PACKAGE_TYPE = com.apple.package-type.bundle.unit-test\n"),
        std::string("    PRODUCT_BUNDLE_PACKAGE_TYPE = BNDL\n"),
        std::string("    ENABLE_TESTING_SEARCH_PATHS = YES\n"),
        "    TEST_HOST = " + build + "/Host.app/Contents/MacOS/Host\n",
        "    TARGET_BUILD_DIR = " + build + "/Host.app/Contents/PlugIns\n"})
    CHECK_CONTAINS(result.out, line);
}

namespace {

struct TestBuild {
  ut::RunResult result;
  std::string products; // where the .xctestrun file is
};

std::string makeReference(const char *id, const char *name) {
  return std::string("<BuildableReference BlueprintIdentifier=\"") + id +
         "\" BlueprintName=\"" + name +
         "\" ReferencedContainer=\"container:unit-tests.xcodeproj\"/>";
}

// build-for-testing of the unit-tests project with a scheme S whose test
// action has the given content, and a test plan P.xctestplan.
TestBuild buildForTesting(const std::string &testAction) {
  const std::string bin = harness::makeFakeToolchain();
  const std::string dir = harness::copyProject("unit-tests");
  const std::string schemes =
      dir + "/unit-tests.xcodeproj/xcshareddata/xcschemes";
  REQUIRE(ut::makeDirs(schemes));
  REQUIRE(ut::writeFile(
      schemes + "/S.xcscheme",
      "<Scheme version=\"1.7\"><BuildAction><BuildActionEntries>"
      "<BuildActionEntry buildForTesting=\"YES\" buildForRunning=\"YES\">" +
          makeReference("7E8D673DE1E312596085C653", "Host") +
          "</BuildActionEntry></BuildActionEntries></BuildAction>" +
          testAction + "</Scheme>"));
  REQUIRE(ut::writeFile(
      dir + "/P.xctestplan",
      "{\"configurations\":[{\"name\":\"One\",\"options\":{}},"
      "{\"name\":\"Two\",\"options\":{\"language\":\"de\","
      "\"environmentVariableEntries\":[{\"key\":\"CONF\","
      "\"value\":\"2\"}]}}],"
      "\"defaultOptions\":{\"commandLineArgumentEntries\":["
      "{\"argument\":\"-p\"},{\"argument\":\"-off\",\"enabled\":false}]},"
      "\"testTargets\":[{\"selectedTests\":[\"LogicTests/testC\"],"
      "\"target\":{\"containerPath\":\"container:unit-tests.xcodeproj\","
      "\"identifier\":\"917B9F7F8F79FF95B770C040\","
      "\"name\":\"LogicTests\"}}],\"version\":1}"));
  TestBuild build;
  build.products = ut::tmpDir() + "/dd/Build/Products";
  build.result = harness::runProgram(
      {"-scheme", "S", "-derivedDataPath", ut::tmpDir() + "/dd",
       "build-for-testing", "ARCHS=arm64",
       "FRAMEWORK_SEARCH_PATHS=" + makeFramework()},
      dir, {"PATH=" + bin + ":/usr/bin:/bin"});
  return build;
}

std::string makeTestable(const char *id, const char *name,
                         const std::string &content) {
  return "<TestableReference skipped=\"NO\">" + makeReference(id, name) +
         content + "</TestableReference>";
}

// The .xctestrun file, whose name ends with the version of the fake SDK.
plist::Value readTestRun(const std::string &products,
                         const std::string &prefix) {
  std::vector<std::string> names;
  REQUIRE(util::listDirectory(products, names));

  for (const std::string &name : names) {
    if (util::startsWith(name, prefix) && util::endsWith(name, ".xctestrun")) {
      util::Bytes data;
      plist::Value file;
      REQUIRE(util::readFile(products + "/" + name, data));
      REQUIRE(plist::parse(util::toString(data), file));
      return file;
    }
  }

  FAIL("no .xctestrun file " + prefix);
  return plist::Value();
}

} // unnamed namespace

TEST("build-for-testing writes the .xctestrun file of the testables") {
  const TestBuild build = buildForTesting(
      "<TestAction buildConfiguration=\"Debug\" "
      "shouldUseLaunchSchemeArgsEnv=\"NO\" region=\"DE\">"
      "<CommandLineArguments><CommandLineArgument argument=\"-a\" "
      "isEnabled=\"YES\"/></CommandLineArguments><Testables>" +
      makeTestable("2E773A7FCA26F54154F34593", "HostTests",
                   "<SkippedTests><Test Identifier=\"HostTests/testA\"/>"
                   "</SkippedTests>") +
      makeTestable("917B9F7F8F79FF95B770C040", "LogicTests", "") +
      "</Testables></TestAction>");
  REQUIRE(build.result.exitCode == 0);
  CHECK_CONTAINS(build.result.out, "** TEST BUILD SUCCEEDED **");
  CHECK_CONTAINS(build.result.err, "warning: scheme 'S': 'region' of the "
                                   "test action is not followed\n");

  const plist::Value file = readTestRun(build.products, "S_macosx");
  CHECK_EQ(file["__xctestrun_metadata__"]["FormatVersion"].string, "1");
  const plist::Value &host = file["HostTests"];
  CHECK_EQ(host["TestHostPath"].string, "__TESTROOT__/Debug/Host.app");
  CHECK_EQ(host["TestBundlePath"].string,
           "__TESTHOST__/Contents/PlugIns/HostTests.xctest");
  CHECK_EQ(host["TestHostBundleIdentifier"].string, "org.example.Host");
  CHECK_EQ(host["CommandLineArguments"][0].string, "-a");
  CHECK_EQ(host["SkipTestIdentifiers"][0].string, "HostTests/testA");
  const plist::Value &logic = file["LogicTests"];
  CHECK_EQ(logic["TestBundlePath"].string,
           "__TESTROOT__/Debug/LogicTests.xctest");
  CHECK_EQ(logic["RunOrder"].string, "1");
  CHECK_CONTAINS(logic["TestHostPath"].string, "/Agents/xctest");
  CHECK(ut::pathExists(build.products +
                       "/Debug/LogicTests.xctest/Contents/MacOS/LogicTests"));
}

TEST("build-for-testing with a test plan") {
  const TestBuild build = buildForTesting(
      "<TestAction buildConfiguration=\"Debug\"><TestPlans><TestPlanReference "
      "reference=\"container:P.xctestplan\"/></TestPlans></TestAction>");
  REQUIRE(build.result.exitCode == 0);
  CHECK_CONTAINS(build.result.err,
                 "warning: test plan 'P': the option 'language' is not "
                 "written to the .xctestrun file\n");

  const plist::Value file = readTestRun(build.products, "S_P_macosx");
  CHECK_EQ(file["__xctestrun_metadata__"]["FormatVersion"].string, "2");
  const plist::Value &one = file["TestConfigurations"][0]["TestTargets"][0];
  CHECK_EQ(one["BlueprintName"].string, "LogicTests");
  CHECK_EQ(one["CommandLineArguments"].size(), 1u);
  CHECK_EQ(one["OnlyTestIdentifiers"][0].string, "LogicTests/testC");
  CHECK(one["EnvironmentVariables"]["CONF"].string.empty());
  const plist::Value &two = file["TestConfigurations"][1]["TestTargets"][0];
  CHECK_EQ(two["EnvironmentVariables"]["CONF"].string, "2");
}

TEST("build-for-testing needs a scheme, and test stays an error") {
  const ut::RunResult result = runIn({"build-for-testing"});
  CHECK(result.exitCode != 0);
  CHECK_CONTAINS(result.err, "the action 'build-for-testing' needs -scheme");
  CHECK_CONTAINS(runIn({"test"}).err, "the action 'test' is not supported");
}

namespace {

// build-for-testing of the unit-tests project, which has no scheme files.
TestBuild buildScheme(const std::string &dir, const std::string &scheme) {
  const std::string bin = harness::makeFakeToolchain();
  TestBuild build;
  build.products = ut::tmpDir() + "/dd-" + scheme + "/Build/Products";
  build.result = harness::runProgram(
      {"-scheme", scheme, "-derivedDataPath", ut::tmpDir() + "/dd-" + scheme,
       "build-for-testing", "ARCHS=arm64",
       "FRAMEWORK_SEARCH_PATHS=" + makeFramework()},
      dir, {"PATH=" + bin + ":/usr/bin:/bin"});
  return build;
}

std::string listSchemes(const std::string &dir) {
  const std::string out = harness::runProgram({"-list"}, dir).out;
  return out.substr(out.find("Schemes:"));
}

} // unnamed namespace

TEST("without scheme files, an app's scheme tests the tests it hosts") {
  const std::string dir = harness::copyProject("unit-tests");
  // HostTests has a TEST_HOST and gets no line of its own.
  CHECK_EQ(listSchemes(dir), "Schemes:\n        Host\n        LogicTests\n\n");

  const TestBuild host = buildScheme(dir, "Host");
  REQUIRE(host.result.exitCode == 0);
  CHECK_NOT_CONTAINS(host.result.err, "has no test targets");
  const plist::Value file = readTestRun(host.products, "Host_Host_macosx");
  const plist::Value &tests = file["TestConfigurations"][0]["TestTargets"];
  CHECK_EQ(tests.size(), 1u);
  CHECK_EQ(tests[0]["BlueprintName"].string, "HostTests");

  // The schemes of test bundles test themselves, also the hidden ones.
  for (const std::string name : {"HostTests", "LogicTests"}) {
    CHECK_CONTAINS(harness::runProgram({"-scheme", name, "-showTestPlans"},
                                       dir)
                       .out,
                   "        " + name + "\n");
    const TestBuild build = buildScheme(dir, name);
    REQUIRE(build.result.exitCode == 0);
    CHECK_EQ(readTestRun(build.products, name + "_" + name + "_macosx")
                 ["TestConfigurations"][0]["TestTargets"][0]["BlueprintName"]
                     .string,
             name);
  }
}

TEST("a hosted test that does not depend on its app is not in its scheme") {
  const std::string dir = harness::copyProject("unit-tests");
  const std::string path = dir + "/unit-tests.xcodeproj/project.pbxproj";
  std::string text;
  REQUIRE(ut::readFile(path, text));
  const size_t dependency = text.find("7A46AD506232FBF7DAED3012,");
  REQUIRE(dependency != std::string::npos);
  text.erase(dependency, 25);
  REQUIRE(ut::writeFile(path, text));

  CHECK_EQ(listSchemes(dir), "Schemes:\n        Host\n        LogicTests\n\n");
  const TestBuild host = buildScheme(dir, "Host");
  CHECK_EQ(host.result.exitCode, 0);
  CHECK_CONTAINS(host.result.err, "warning: the scheme 'Host' has no test "
                                  "targets\n");
}
