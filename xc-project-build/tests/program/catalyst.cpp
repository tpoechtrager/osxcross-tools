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


// Mac Catalyst, with the project in tests/projects/catalyst: SDKROOT =
// iphoneos and SUPPORTS_MACCATALYST = YES. The expected values are those
// of Apple's xcodebuild 27.3 for this project.

#include <string>
#include <vector>

#include "harness/program.h"
#include "harness/sdk.h"
#include "harness/toolchain.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

const char *const Destination = "generic/platform=macOS,variant=Mac Catalyst";

ut::RunResult run(const std::vector<std::string> &args,
                  const std::string &dir = std::string()) {
  std::vector<std::string> command = {"-project", "catalyst.xcodeproj"};
  command.insert(command.end(), args.begin(), args.end());
  return harness::runProgram(
      command, dir.empty() ? harness::projectDir("catalyst") : dir,
      {"PATH=" + harness::makeFakeSDKs() + ":/usr/bin:/bin"});
}

std::string dryRun(std::vector<std::string> args,
                   const std::string &dir = std::string()) {
  args.push_back("-dry-run");
  const ut::RunResult result = run(args, dir);
  CHECK_EQ(result.exitCode, 0);
  return result.out;
}

// The value of a setting of -showBuildSettings, "" if it is not there.
std::string getSetting(const std::string &settings, const std::string &name) {
  const std::string start = "\n    " + name + " = ";
  const size_t found = settings.rfind(start);

  if (found == std::string::npos)
    return std::string();

  const size_t value = found + start.size();
  return settings.substr(value, settings.find('\n', value) - value);
}

std::string showSettings(const std::vector<std::string> &extra) {
  std::vector<std::string> args = {"-scheme", "capp", "-destination",
                                   Destination, "-showBuildSettings"};
  args.insert(args.end(), extra.begin(), extra.end());
  const ut::RunResult result = run(args);
  CHECK_EQ(result.exitCode, 0);
  return result.out;
}

} // unnamed namespace

TEST("catalyst: target, search paths and directory of the products") {
  const std::string out =
      dryRun({"-scheme", "capp", "-destination", Destination});
  const std::string sdk = harness::fakeSDKPath("macosx");

  CHECK_CONTAINS(out, "-target arm64-apple-ios15.0-macabi");
  CHECK_CONTAINS(out, "-target x86_64-apple-ios15.0-macabi");
  CHECK_CONTAINS(out, "-isysroot " + sdk);
  CHECK_CONTAINS(out, "-isystem " + sdk + "/System/iOSSupport/usr/include");
  CHECK_CONTAINS(out, "-iframework " + sdk +
                          "/System/iOSSupport/System/Library/Frameworks");
  CHECK_CONTAINS(out, "-iframework " + sdk +
                          "/System/iOSSupport/System/Library/SubFrameworks");
  CHECK_CONTAINS(out, "-L" + sdk + "/System/iOSSupport/usr/lib");
  CHECK_CONTAINS(out, "/Build/Products/Debug-maccatalyst/capp.app/Contents/"
                      "MacOS/capp");
  CHECK_CONTAINS(out, "Debug-maccatalyst/cfw.framework/Versions/A/cfw");
  CHECK_CONTAINS(out, "-DSDK_IS_MACOSX");
  CHECK_NOT_CONTAINS(out, "-DSDK_IS_IPHONEOS");
  CHECK_CONTAINS(out, "-o runtime");
}

TEST("catalyst: platform filters take maccatalyst, not ios or macos") {
  const std::string out =
      dryRun({"-scheme", "capp", "-destination", Destination});

  CHECK_CONTAINS(out, "only_cat.c");
  CHECK_NOT_CONTAINS(out, "only_ios.c");
  CHECK_NOT_CONTAINS(out, "only_mac.c");
  CHECK_CONTAINS(out, "-framework UIKit");
  CHECK_NOT_CONTAINS(out, "-framework CoreText");
  CHECK_NOT_CONTAINS(out, "-framework Cocoa");
}

TEST("catalyst: a filtered dependency is not built") {
  const std::string dir = harness::copyProject("catalyst");
  const std::string file = dir + "/catalyst.xcodeproj/project.pbxproj";
  std::string text;
  REQUIRE(ut::readFile(file, text));

  // The dependency of capp on cbundle, only for iOS.
  const std::string dependency =
      "isa = PBXTargetDependency;\n\t\t\ttarget = 6CDC54C85283D9CCB97A6BA1;";
  const size_t at = text.find(dependency);
  REQUIRE(at != std::string::npos);
  text.insert(at, "platformFilter = ios; ");
  REQUIRE(ut::writeFile(file, text));

  const auto build = [&dir](const std::string &destination) {
    return dryRun({"-target", "capp", "-sdk", destination}, dir);
  };

  CHECK_CONTAINS(build("iphoneos"), "bundle.m");
  CHECK_NOT_CONTAINS(build("macosx"), "bundle.m");
  CHECK_NOT_CONTAINS(dryRun({"-scheme", "capp", "-destination", Destination},
                            dir),
                     "bundle.m");
}

TEST("catalyst: the destinations and SDKs that build for it") {
  const std::string triple = "-apple-ios15.0-macabi";

  CHECK_CONTAINS(dryRun({"-scheme", "capp"}), triple);
  CHECK_CONTAINS(dryRun({"-scheme", "capp", "-sdk", "macosx"}), triple);
  CHECK_CONTAINS(dryRun({"-scheme", "capp", "-destination",
                         "platform=macOS"}),
                 triple);
  CHECK_CONTAINS(dryRun({"-scheme", "capp", "-destination",
                         "platform=macOS,variant=maccatalyst"}),
                 triple);
  CHECK_CONTAINS(dryRun({"-scheme", "capp", "-sdk", "iphoneos",
                         "-destination", Destination}),
                 triple);
  CHECK_CONTAINS(dryRun({"-target", "capp", "SDKROOT=macosx",
                         "SDK_VARIANT=iosmac"}),
                 triple);

  // As Xcode 27.3, also SDKROOT= and -sdk macosx leave it to the project,
  // and with a destination any SDK does.
  CHECK_CONTAINS(dryRun({"-scheme", "capp", "-sdk", "macosx", "-destination",
                         "platform=macOS"}),
                 triple);
  CHECK_CONTAINS(dryRun({"-scheme", "capp", "SDKROOT=macosx"}), triple);
  CHECK_CONTAINS(dryRun({"-scheme", "capp", "SDKROOT=iphoneos",
                         "-destination", "platform=macOS"}),
                 triple);
  CHECK_NOT_CONTAINS(dryRun({"-scheme", "capp", "SDKROOT=iphoneos"}), "macabi");

  CHECK_NOT_CONTAINS(dryRun({"-scheme", "capp", "-sdk", "iphoneos"}), "macabi");
  CHECK_NOT_CONTAINS(dryRun({"-target", "capp"}), "macabi");
  CHECK_NOT_CONTAINS(dryRun({"-target", "capp", "-sdk", "macosx"}), "macabi");
}

TEST("catalyst: a target that does not support it has no destination") {
  const ut::RunResult result = run({"-scheme", "capp", "-destination",
                                    Destination, "SUPPORTS_MACCATALYST=NO",
                                    "-dry-run"});
  CHECK_EQ(result.exitCode, 70);
  CHECK_CONTAINS(result.err,
                 "Unable to find a destination matching the provided "
                 "destination specifier");
}

TEST("catalyst: a dependency that does not support it is built for iOS") {
  const std::string dir = harness::copyProject("catalyst");
  const std::string file = dir + "/catalyst.xcodeproj/project.pbxproj";
  std::string text;
  REQUIRE(ut::readFile(file, text));
  const size_t at = text.find("\"PRODUCT_NAME\" = \"$(TARGET_NAME)\";\n\t\t\t"
                              "\t\"SKIP_INSTALL\" = YES;");
  REQUIRE(at != std::string::npos);
  text.insert(at, "\"SUPPORTS_MACCATALYST\" = NO; ");
  REQUIRE(ut::writeFile(file, text));

  const ut::RunResult result =
      run({"-scheme", "capp", "-destination", Destination, "-dry-run"}, dir);
  CHECK_EQ(result.exitCode, 0);
  CHECK_CONTAINS(result.out, "Debug-iphoneos/libcstat.a");
  CHECK_CONTAINS(result.err + result.out,
                 "target 'cstat' does not support Mac Catalyst");
}

TEST("catalyst: an SDK without System/iOSSupport cannot build it") {
  const std::string bin = harness::makeFakeSDKs();
  ut::removeAll(harness::fakeSDKPath("macosx") +
                "/System/iOSSupport");
  const ut::RunResult result = harness::runProgram(
      {"-project", "catalyst.xcodeproj", "-scheme", "capp", "-destination",
       Destination, "-dry-run"},
      harness::projectDir("catalyst"), {"PATH=" + bin + ":/usr/bin:/bin"});
  CHECK_EQ(result.exitCode, 70);
  CHECK_CONTAINS(result.err, "Mac Catalyst needs a macOS SDK with "
                             "System/iOSSupport");
}

TEST("catalyst: settings") {
  const std::string settings = showSettings({});
  CHECK_EQ(getSetting(settings, "PLATFORM_NAME"), "macosx");
  CHECK_EQ(getSetting(settings, "IS_MACCATALYST"), "YES");
  CHECK_EQ(getSetting(settings, "EFFECTIVE_PLATFORM_NAME"), "-maccatalyst");
  CHECK_EQ(getSetting(settings, "LLVM_TARGET_TRIPLE_SUFFIX"), "-macabi");
  CHECK_EQ(getSetting(settings, "IPHONEOS_DEPLOYMENT_TARGET"), "15.0");
  CHECK_EQ(getSetting(settings, "MACOSX_DEPLOYMENT_TARGET"), "12.0");
  CHECK_EQ(getSetting(settings, "ENABLE_HARDENED_RUNTIME"), "YES");
  CHECK_EQ(getSetting(settings, "PRODUCT_BUNDLE_IDENTIFIER"),
           "org.example.capp");
  CHECK_EQ(getSetting(settings, "LD_RUNPATH_SEARCH_PATHS"),
           "@loader_path/../Frameworks @executable_path/Frameworks "
           "@executable_path/../Frameworks");
}

TEST("catalyst: the macOS deployment target comes from the iOS one") {
  const auto check = [](const std::string &given, const std::string &ios,
                        const std::string &macos) {
    ut::Context context(given);
    const std::string settings = showSettings(
        {"IPHONEOS_DEPLOYMENT_TARGET=" + given,
         "MACOSX_DEPLOYMENT_TARGET=13.0"});
    CHECK_EQ(getSetting(settings, "IPHONEOS_DEPLOYMENT_TARGET"), ios);
    CHECK_EQ(getSetting(settings, "MACOSX_DEPLOYMENT_TARGET"), macos);
  };

  check("13.0", "13.1", "10.15");
  check("14", "14", "11.0");
  check("16.7", "16.7", "10.15");
  check("99", "26.5", "26.5");
}

TEST("catalyst: a derived bundle identifier") {
  const std::string name = "DERIVE_MACCATALYST_PRODUCT_BUNDLE_IDENTIFIER=YES";
  CHECK_EQ(getSetting(showSettings({name}), "PRODUCT_BUNDLE_IDENTIFIER"),
           "maccatalyst.org.example.capp");
  CHECK_EQ(getSetting(showSettings({name,
                                    "PRODUCT_BUNDLE_IDENTIFIER=maccatalyst.a"}),
                      "PRODUCT_BUNDLE_IDENTIFIER"),
           "maccatalyst.a");
}

TEST("catalyst: showdestinations") {
  const ut::RunResult result = run({"-scheme", "capp", "-showdestinations"});
  CHECK_EQ(result.exitCode, 0);
  CHECK_CONTAINS(
      result.out,
      "\t\t{ platform:macOS, variant:Mac Catalyst, name:Any Mac }\n");
  // As Xcode 27.3: iOS stays, and there is no native macOS.
  CHECK_CONTAINS(result.out, "{ platform:iOS, ");
  CHECK_NOT_CONTAINS(result.out, "{ platform:macOS, name:Any Mac }");
}

namespace {

// The warning about TARGETED_DEVICE_FAMILY, for the target capp.
std::string familyWarning(const std::string &value) {
  return "TARGETED_DEVICE_FAMILY value " + value +
         "does not contain any device family values compatible with the Mac "
         "Catalyst platform.";
}

} // unnamed namespace

TEST("catalyst: a warning without a device family of the Mac") {
  const auto warnings = [](const std::string &families) {
    return run({"-scheme", "capp", "-destination", Destination,
                "TARGETED_DEVICE_FAMILY=" + families, "-dry-run"})
        .err;
  };

  CHECK_CONTAINS(warnings("1"), familyWarning("(1) "));
  CHECK_CONTAINS(warnings("1"), "(in target 'capp' from project 'catalyst')");
  CHECK_NOT_CONTAINS(warnings("1"), "(in target 'ctool'");
  CHECK_CONTAINS(warnings(""), familyWarning(""));
  CHECK_NOT_CONTAINS(warnings("2"), "TARGETED_DEVICE_FAMILY");
  CHECK_NOT_CONTAINS(warnings("6"), "TARGETED_DEVICE_FAMILY");
}

TEST("catalyst: a compiler that does not know the triple is an error") {
  const std::string bin = harness::makeFakeToolchain();
  const auto build = [&bin](const std::string &environment) {
    return harness::runProgram(
        {"-project", "catalyst.xcodeproj", "-scheme", "ctool", "-destination",
         Destination, "-derivedDataPath", ut::tmpDir() + "/dd"},
        harness::projectDir("catalyst"),
        {"PATH=" + bin + ":/usr/bin:/bin", environment});
  };

  const ut::RunResult old = build("FAKE_NO_MACABI=1");
  CHECK_EQ(old.exitCode, 65);
  CHECK_CONTAINS(old.err, "error: the compiler of the toolchain does not know "
                          "the target arm64-apple-ios15.0-macabi; Mac Catalyst "
                          "needs Clang 9 or later");
  CHECK_CONTAINS(old.err, "** BUILD FAILED **");
  CHECK_NOT_CONTAINS(build("FAKE_NO_MACABI=").err,
                     "does not know the target");
}

namespace {

// A scheme that builds the targets in this order and runs one of them.
void writeScheme(const std::string &dir, const std::string &name,
                 const std::vector<std::string> &targets,
                 const std::string &run = std::string()) {
  const auto reference = [](const std::string &target) {
    return "<BuildableReference BlueprintIdentifier=\"X\" BlueprintName=\"" +
           target +
           "\" ReferencedContainer=\"container:catalyst.xcodeproj\"/>";
  };
  std::string text = "<Scheme><BuildAction><BuildActionEntries>";

  for (const std::string &target : targets)
    text += "<BuildActionEntry buildForRunning=\"YES\" "
            "buildForArchiving=\"YES\">" +
            reference(target) + "</BuildActionEntry>";

  text += "</BuildActionEntries></BuildAction><LaunchAction "
          "buildConfiguration=\"Debug\">";

  if (!run.empty())
    text += "<BuildableProductRunnable>" + reference(run) +
            "</BuildableProductRunnable>";

  REQUIRE(ut::writeFile(dir + "/catalyst.xcodeproj/xcshareddata/xcschemes/" +
                            name + ".xcscheme",
                        text + "</LaunchAction></Scheme>\n"));
}

} // unnamed namespace

// As Xcode 27.3 chooses for schemes with several targets.
TEST("catalyst: what a scheme with several targets is built for") {
  const std::string dir = harness::copyProject("catalyst");
  const std::string file = dir + "/catalyst.xcodeproj/project.pbxproj";
  std::string text;
  REQUIRE(ut::readFile(file, text));

  // Adds settings to a build configuration.
  const auto add = [&text](const std::string &configuration,
                           const std::string &settings) {
    const std::string start = "\"PRODUCT_NAME\" = \"$(TARGET_NAME)\";";
    const size_t object =
        text.find(configuration + " = {\n\t\t\tisa = XCBuildConfiguration");
    REQUIRE(object != std::string::npos);
    const size_t at = text.find(start, object);
    REQUIRE(at != std::string::npos);
    text.insert(at, settings);
  };

  // cstat does not support Mac Catalyst, ctool is a tool of macOS.
  for (const char *cstat : {"664700607AF3CF029EFB26A7",
                            "DC9168FE2F41595214DB2C38"})
    add(cstat, "\"SUPPORTS_MACCATALYST\" = NO; ");

  for (const char *ctool : {"8C4F8D62B16B2CF1FF922CFC",
                            "3FE1A23E6E0FAF8CE38A4854"})
    add(ctool, "\"SDKROOT\" = macosx; ");

  REQUIRE(ut::writeFile(file, text));
  writeScheme(dir, "libFirst", {"cstat", "capp"}, "capp");
  writeScheme(dir, "noRun", {"cstat", "capp"});
  writeScheme(dir, "runOther", {"capp", "cstat"}, "cstat");
  writeScheme(dir, "toolNoRun", {"capp", "ctool"});
  writeScheme(dir, "runTool", {"capp", "ctool"}, "ctool");
  writeScheme(dir, "runApp", {"ctool", "capp"}, "capp");

  const auto isCatalyst = [&dir](const std::string &scheme) {
    ut::Context context(scheme);
    const std::string out = dryRun({"-scheme", scheme}, dir);
    return out.find("Debug-maccatalyst/capp.app") != std::string::npos;
  };

  CHECK(isCatalyst("libFirst"));
  CHECK(isCatalyst("noRun"));
  CHECK(!isCatalyst("runOther"));
  CHECK(!isCatalyst("toolNoRun"));
  CHECK(!isCatalyst("runTool"));
  CHECK(isCatalyst("runApp"));
}

// As Xcode 27.3: without a destination, archive and install take iOS.
TEST("catalyst: archive and install without a destination") {
  for (const char *action : {"archive", "install"}) {
    ut::Context context(action);
    CHECK_NOT_CONTAINS(dryRun({"-scheme", "capp", action}), "macabi");
    CHECK_CONTAINS(dryRun({"-scheme", "capp", "-sdk", "macosx", action}),
                   "macabi");
    CHECK_CONTAINS(dryRun({"-scheme", "capp", "-destination",
                           "generic/platform=macOS", action}),
                   "macabi");
  }
}

// As Xcode 27.3: an iOS library that does not set SUPPORTS_MACCATALYST is
// built for Mac Catalyst, one of macOS is not.
TEST("catalyst: a library without SUPPORTS_MACCATALYST") {
  const std::string dir = harness::copyProject("static-libs");
  const std::string file = dir + "/static-libs.xcodeproj/project.pbxproj";
  const auto run = [&dir](const std::vector<std::string> &args) {
    std::vector<std::string> command = {"-scheme", "util", "-configuration",
                                        "Release"};
    command.insert(command.end(), args.begin(), args.end());
    return harness::runProgram(
        command, dir, {"PATH=" + harness::makeFakeSDKs() + ":/usr/bin:/bin"});
  };
  const std::vector<std::string> catalyst = {"-destination", Destination,
                                             "-showBuildSettings"};

  // macOS, as the project is: no such destination.
  CHECK_EQ(run(catalyst).exitCode, 64);
  CHECK_NOT_CONTAINS(run({"-showdestinations"}).out, "Catalyst");

  std::string text;
  REQUIRE(ut::readFile(file, text));
  const size_t at = text.find("SDKROOT = macosx;");
  REQUIRE(at != std::string::npos);
  text.replace(at, 17,
               "SDKROOT = iphoneos; IPHONEOS_DEPLOYMENT_TARGET = 15.0;");
  REQUIRE(ut::writeFile(file, text));

  CHECK_EQ(getSetting(run(catalyst).out, "IS_MACCATALYST"), "YES");
  CHECK_CONTAINS(run({"-showdestinations"}).out, "Mac Catalyst");
  CHECK_EQ(getSetting(run({"-showBuildSettings"}).out, "IS_MACCATALYST"),
           "YES");
}

// As Xcode 27.3: next to a tool of macOS, platform=macOS leaves an iOS app
// without Mac Catalyst an iOS app.
TEST("catalyst: platform=macOS with targets of macOS and iOS") {
  const std::string dir = harness::copyProject("catalyst");
  const std::string file = dir + "/catalyst.xcodeproj/project.pbxproj";
  std::string text;
  REQUIRE(ut::readFile(file, text));

  const auto add = [&text](const std::string &configuration,
                           const std::string &settings) {
    const std::string start = "\"PRODUCT_NAME\" = \"$(TARGET_NAME)\";";
    const size_t object =
        text.find(configuration + " = {\n\t\t\tisa = XCBuildConfiguration");
    REQUIRE(object != std::string::npos);
    text.insert(text.find(start, object), settings);
  };

  for (const char *ctool : {"8C4F8D62B16B2CF1FF922CFC",
                            "3FE1A23E6E0FAF8CE38A4854"})
    add(ctool, "\"SDKROOT\" = macosx; ");

  REQUIRE(ut::writeFile(file, text));
  writeScheme(dir, "both", {"capp", "ctool"}, "ctool");

  const std::string out =
      dryRun({"-scheme", "both", "-destination", "platform=macOS",
              "SUPPORTS_MACCATALYST=NO"},
             dir);
  CHECK_CONTAINS(out, "Debug-iphoneos/capp.app");
  CHECK_CONTAINS(out, "Debug/ctool");
  CHECK_NOT_CONTAINS(out, "Debug/capp.app");

  // Without a target of macOS, as before, the destination decides.
  CHECK_CONTAINS(dryRun({"-scheme", "capp", "-destination", "platform=macOS",
                         "SUPPORTS_MACCATALYST=NO"},
                        dir),
                 "Debug/capp.app");
}
