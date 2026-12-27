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

// -create-xcframework. The expected values are those of xcodebuild of Xcode
// 27.3 for libraries made by Apple's tools.

#include <sys/stat.h>

#include <string>
#include <vector>

#include "common/base/plist/plist.h"
#include "common/base/util/file.h"
#include "harness/xcframework.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

using harness::CPUARM64;
using harness::CPUX8664;
using harness::createXCFramework;
using harness::createXCFrameworks;
using harness::makeArchive;
using harness::makeLibrary;
using harness::makeMachO;
using harness::writeInput;
using harness::writeLibraries;
using harness::xcDir;

namespace {

plist::Value readPlist(const std::string &path) {
  std::string text;
  plist::Value value;
  REQUIRE(ut::readFile(path, text));
  REQUIRE(plist::parse(text, value));
  return value;
}

} // unnamed namespace

TEST("-create-xcframework writes Apple's Info.plist") {
  writeLibraries();
  const ut::RunResult result = createXCFramework(
      {"-library", "mac/libGreet.a", "-headers", "headers", "-library",
       "sim/libGreet.a", "-output", "out/Greet.xcframework"});
  CHECK_EQ(result.exitCode, 0);
  CHECK_EQ(result.out, "xcframework successfully written out to: " + xcDir() +
                           "/out/Greet.xcframework\n");
  std::string text;
  REQUIRE(ut::readFile(xcDir() + "/out/Greet.xcframework/Info.plist", text));
  CHECK_EQ(text,
           "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
           "<!DOCTYPE plist PUBLIC \"-//Apple//DTD PLIST 1.0//EN\" "
           "\"http://www.apple.com/DTDs/PropertyList-1.0.dtd\">\n"
           "<plist version=\"1.0\">\n<dict>\n"
           "\t<key>AvailableLibraries</key>\n\t<array>\n\t\t<dict>\n"
           "\t\t\t<key>BinaryPath</key>\n\t\t\t<string>libGreet.a</string>\n"
           "\t\t\t<key>HeadersPath</key>\n\t\t\t<string>Headers</string>\n"
           "\t\t\t<key>LibraryIdentifier</key>\n"
           "\t\t\t<string>macos-arm64_x86_64</string>\n"
           "\t\t\t<key>LibraryPath</key>\n\t\t\t<string>libGreet.a</string>\n"
           "\t\t\t<key>SupportedArchitectures</key>\n\t\t\t<array>\n"
           "\t\t\t\t<string>arm64</string>\n\t\t\t\t<string>x86_64</string>\n"
           "\t\t\t</array>\n"
           "\t\t\t<key>SupportedPlatform</key>\n\t\t\t<string>macos</string>\n"
           "\t\t</dict>\n\t\t<dict>\n"
           "\t\t\t<key>BinaryPath</key>\n\t\t\t<string>libGreet.a</string>\n"
           "\t\t\t<key>LibraryIdentifier</key>\n"
           "\t\t\t<string>ios-arm64-simulator</string>\n"
           "\t\t\t<key>LibraryPath</key>\n\t\t\t<string>libGreet.a</string>\n"
           "\t\t\t<key>SupportedArchitectures</key>\n\t\t\t<array>\n"
           "\t\t\t\t<string>arm64</string>\n\t\t\t</array>\n"
           "\t\t\t<key>SupportedPlatform</key>\n\t\t\t<string>ios</string>\n"
           "\t\t\t<key>SupportedPlatformVariant</key>\n"
           "\t\t\t<string>simulator</string>\n"
           "\t\t</dict>\n\t</array>\n"
           "\t<key>CFBundlePackageType</key>\n\t<string>XFWK</string>\n"
           "\t<key>XCFrameworkFormatVersion</key>\n\t<string>1.0</string>\n"
           "</dict>\n</plist>\n");
  CHECK(ut::pathExists(xcDir() + "/out/Greet.xcframework/macos-arm64_x86_64/"
                                 "Headers/greet.h"));
}

TEST("-create-xcframework takes frameworks with versions and dSYMs") {
  createXCFrameworks(xcDir() + "/out");
  const std::string output = xcDir() + "/out/Dyn.xcframework";
  const plist::Value value = readPlist(output + "/Info.plist");
  const plist::Value &mac = value["AvailableLibraries"][0];
  CHECK_EQ(mac["BinaryPath"].string, "Dyn.framework/Versions/A/Dyn");
  CHECK_EQ(mac["DebugSymbolsPath"].string, "dSYMs");
  CHECK_EQ(value["AvailableLibraries"][1]["BinaryPath"].string,
           "Dyn.framework/Dyn");
  CHECK(ut::pathExists(output + "/macos-arm64/dSYMs/Dyn.framework.dSYM/"
                                "Contents/Info.plist"));
  CHECK(ut::pathExists(output + "/macos-arm64/Dyn.framework/Headers/Dyn.h"));
}

TEST("-create-xcframework refuses what Apple's refuses") {
  writeLibraries();
  writeInput("two/libGreet.a",
             makeArchive({makeMachO(CPUARM64, 1), makeMachO(CPUARM64, 2)}));
  writeInput("x86/libGreet.a", makeLibrary(CPUX8664, 1));
  writeInput("lib.o", makeMachO(CPUARM64, 1));
  writeInput("text.a", "text\n");
  const std::string d = xcDir();

  static const char *const Mixed =
      "an xcframework cannot contain both frameworks and libraries.";
  const struct {
    std::vector<std::string> args;
    std::string message;
  } cases[] = {
      {{"-library", "mac/libGreet.a"}, "error: no output was specified."},
      {{"-output", "a.xcframework"},
       "error: at least one framework or library must be specified."},
      {{"-library", "mac/libGreet.a", "-output", "a.framework"},
       "error: the output path must end with the extension 'xcframework'."},
      {{"-library", "nope.a", "-output", "a.xcframework"},
       "error: the path does not point to a valid library: " + d + "/nope.a"},
      {{"-framework", "nope.framework", "-output", "a.xcframework"},
       "error: the path does not point to a valid framework: " + d +
           "/nope.framework"},
      {{"-library", "fw-mac/Dyn.framework", "-output", "a.xcframework"},
       "error: unable to read the file at '" + d + "/fw-mac/Dyn.framework'"},
      {{"-headers", "headers", "-library", "mac/libGreet.a"},
       "error: headers are only allowed with the use of '-library'."},
      {{"-debug-symbols", d, "-library", "mac/libGreet.a"},
       "error: debug symbols can only be specified using '-framework' or "
       "'-library'."},
      {{"-framework", "fw-mac/Dyn.framework", "-debug-symbols",
        "Dyn.framework.dSYM", "-output", "a.xcframework"},
       "error: the path does not point to a valid debug symbols file: "
       "Dyn.framework.dSYM"},
      {{"-library", "mac/libGreet.a", "-library", "x86/libGreet.a", "-output",
        "a.xcframework"},
       "Both 'macos-x86_64' and 'macos-arm64_x86_64' represent two "
       "equivalent library definitions."},
      {{"-library", "ios/libGreet.a", "-library", "dylib-mac/libPlain.dylib",
        "-output", "a.xcframework"},
       "An XCFramework cannot be composed of different library types: "
       "'dynamic library' and 'static library'."},
      {{"-framework", "fw-ios/Dyn.framework", "-library", "mac/libGreet.a",
        "-output", "a.xcframework"},
       std::string("error: ") + Mixed},
      {{"-library", "lib.o", "-output", "a.xcframework"},
       "Unknown library type with extension 'o' in library 'macos-arm64'."},
      {{"-library", "text.a", "-output", "a.xcframework"},
       "error: unable to create a Mach-O from the binary at '" + d +
           "/text.a'"},
      {{"-library", "two/libGreet.a", "-output", "a.xcframework"},
       "error: binaries with multiple platforms are not supported '" + d +
           "/two/libGreet.a'"},
      {{"-library"}, "error: expected parameter to argument."},
      {{"-output", "a.xcframework", "-output", "b.xcframework"},
       "error: only a single output location may be specified."},
      {{"-foo"}, "error: invalid argument '-foo'."},
  };

  for (const auto &entry : cases) {
    ut::Context context(entry.message);
    const ut::RunResult result = createXCFramework(entry.args);
    CHECK_EQ(result.exitCode, 70);
    CHECK_EQ(result.err, entry.message + "\n");
    CHECK(!ut::pathExists(d + "/a.xcframework"));
  }
}

TEST("-create-xcframework does not overwrite") {
  writeLibraries();
  CHECK_EQ(createXCFramework(
               {"-library", "mac/libGreet.a", "-output", "a.xcframework"})
               .exitCode,
           0);
  std::string before;
  std::string after;
  REQUIRE(ut::readFile(xcDir() + "/a.xcframework/Info.plist", before));
  const ut::RunResult result = createXCFramework(
      {"-library", "mac/libGreet.a", "-output", "a.xcframework"});
  CHECK_EQ(result.exitCode, 70);
  CHECK_CONTAINS(result.err, "because an item with the same name already "
                             "exists.");
  REQUIRE(ut::readFile(xcDir() + "/a.xcframework/Info.plist", after));
  CHECK_EQ(after, before);
}

namespace {

// The module of an architecture in dir, a .swiftmodule directory below
// xcDir(), with or without interfaces.
void writeSwiftModule(const std::string &dir, bool interfaces) {
  const std::string base = dir + "/arm64-apple-macos";
  writeInput(base + ".swiftmodule", "binary\n");
  writeInput(base + ".swiftdoc", "doc\n");
  writeInput(dir + "/Project/arm64-apple-macos.swiftsourceinfo", "info\n");

  if (interfaces) {
    writeInput(base + ".swiftinterface", "// interface\n");
    writeInput(base + ".private.swiftinterface", "// private\n");
  }
}

} // unnamed namespace

TEST("-create-xcframework leaves the binary Swift modules out") {
  writeLibraries();
  writeSwiftModule("fw-mac/Dyn.framework/Versions/A/Modules/Dyn.swiftmodule",
                   true);
  REQUIRE(ut::makeSymlink(
      "Versions/Current/Modules",
      xcDir() + "/fw-mac/Dyn.framework/Modules"));
  // A library has its module next to it, named without "lib".
  writeSwiftModule("mac/Greet.swiftmodule", false);
  writeSwiftModule("mac/Other.swiftmodule", true);
  writeSwiftModule("mac/libGreet.swiftmodule", true);

  for (const bool internal : {false, true}) {
    ut::Context context(internal ? "internal" : "public");
    const std::string fw = internal ? "i/Dyn.xcframework" : "Dyn.xcframework";
    const std::string lib =
        internal ? "i/Greet.xcframework" : "Greet.xcframework";
    std::vector<std::string> args = {"-framework", "fw-mac/Dyn.framework",
                                     "-output", fw};

    if (internal)
      args.push_back("-allow-internal-distribution");

    const ut::RunResult framework = createXCFramework(args);
    CHECK_EQ(framework.err, "");
    REQUIRE(framework.exitCode == 0);
    args = {"-library", "mac/libGreet.a", "-output", lib};

    if (internal)
      args.push_back("-allow-internal-distribution");

    REQUIRE(createXCFramework(args).exitCode == 0);

    const std::string modules[] = {
        xcDir() + "/" + fw +
            "/macos-arm64/Dyn.framework/Modules/Dyn.swiftmodule",
        xcDir() + "/" + lib + "/macos-arm64_x86_64/Greet.swiftmodule"};

    for (const std::string &module : modules) {
      ut::Context each(module);
      CHECK_EQ(ut::pathExists(module + "/arm64-apple-macos.swiftmodule"),
               internal);
      CHECK(ut::pathExists(module + "/arm64-apple-macos.swiftdoc"));
      CHECK(ut::pathExists(module +
                           "/Project/arm64-apple-macos.swiftsourceinfo"));
    }

    CHECK(ut::pathExists(modules[0] +
                         "/arm64-apple-macos.private.swiftinterface"));
    CHECK(!ut::pathExists(xcDir() + "/" + lib +
                          "/macos-arm64_x86_64/Other.swiftmodule"));
    CHECK(!ut::pathExists(xcDir() + "/" + lib +
                          "/macos-arm64_x86_64/libGreet.swiftmodule"));
  }

  // The input keeps its module.
  CHECK(ut::pathExists(xcDir() + "/mac/Greet.swiftmodule/"
                                 "arm64-apple-macos.swiftmodule"));
}

TEST("-create-xcframework needs the interfaces of a Swift framework") {
  writeLibraries();
  writeSwiftModule("fw-ios/Dyn.framework/Modules/Dyn.swiftmodule", false);
  const std::vector<std::string> args = {
      "-framework", "fw-ios/Dyn.framework", "-output", "Dyn.xcframework"};
  const ut::RunResult result = createXCFramework(args);
  CHECK_EQ(result.exitCode, 70);
  CHECK_EQ(result.err, "No 'swiftinterface' files found within '" + xcDir() +
                           "/fw-ios/Dyn.framework/Modules/"
                           "Dyn.swiftmodule'.\n");
  CHECK(!ut::pathExists(xcDir() + "/Dyn.xcframework"));
}

namespace {

std::vector<std::string> createFramework(const std::string &input,
                                         const std::string &output) {
  return {"-framework", input, "-output", output};
}

} // unnamed namespace

// The binary modules are removed from the copy, never from the input.
TEST("-create-xcframework removes nothing through links out of a framework") {
  const std::string framework = "fw-ios/Dyn.framework";

  for (const bool absolute : {true, false}) {
    for (const std::string link : {"Modules", "Modules/Dyn.swiftmodule"}) {
      ut::Context context(link + (absolute ? " absolute" : " relative"));
      REQUIRE(util::removeTree(xcDir()));
      writeLibraries();
      const bool whole = link == "Modules";
      const std::string original =
          whole ? "elsewhere/Modules/Dyn.swiftmodule"
                : "elsewhere/Dyn.swiftmodule";
      writeSwiftModule(original, true);
      REQUIRE(util::makeDirectories(
          util::getDirName(xcDir() + "/" + framework + "/" + link)));
      const std::string target =
          whole ? "elsewhere/Modules" : "elsewhere/Dyn.swiftmodule";
      REQUIRE(ut::makeSymlink(
          absolute ? xcDir() + "/" + target
                   : (whole ? "../../" : "../../../") + target,
          xcDir() + "/" + framework + "/" + link));

      const ut::RunResult result =
          createXCFramework(createFramework(framework, "Out.xcframework"));
      CHECK_EQ(result.exitCode, 70);
      CHECK_CONTAINS(result.err, "is a link out of its framework");
      CHECK(!ut::pathExists(xcDir() + "/Out.xcframework"));
      CHECK(ut::pathExists(xcDir() + "/" + original +
                           "/arm64-apple-macos.swiftmodule"));
    }
  }
}

TEST("-create-xcframework reports a directory that it cannot list") {
  writeLibraries();
  writeSwiftModule("fw-ios/Dyn.framework/Modules/Dyn.swiftmodule", true);
  const std::string modules = xcDir() + "/fw-ios/Dyn.framework/Modules";
  // Its entries can be opened, but their names are not listed.
  REQUIRE(chmod(modules.c_str(), 0111) == 0);
  const ut::RunResult result = createXCFramework(
      createFramework("fw-ios/Dyn.framework", "Dyn.xcframework"));
  chmod(modules.c_str(), 0755);
  CHECK_EQ(result.exitCode, 70);
  CHECK_CONTAINS(result.err, "error: unable to list '" + modules + "': ");
  CHECK(!ut::pathExists(xcDir() + "/Dyn.xcframework"));
}

// The same link names another directory from the copy than from the input.
TEST("-create-xcframework refuses a link that leads elsewhere in the copy") {
  writeLibraries();
  // The input's Modules has no binary modules, only interfaces.
  const std::string modules = "../Shared/Dyn.swiftmodule";
  REQUIRE(util::makeDirectories(util::getDirName(xcDir() + "/" + modules +
                                                 "/x")));
  writeInput(modules + "/arm64-apple-macos.swiftinterface", "//\n");
  REQUIRE(ut::makeSymlink("../../../Shared",
                          xcDir() + "/fw-ios/Dyn.framework/Modules"));
  const std::string other = "out/Shared/Dyn.swiftmodule/other.swiftmodule";
  REQUIRE(util::makeDirectories(util::getDirName(xcDir() + "/" + other)));
  writeInput(other, "other\n");
  const ut::RunResult result = createXCFramework(
      createFramework("fw-ios/Dyn.framework", "out/Out.xcframework"));
  CHECK_EQ(result.exitCode, 70);
  CHECK_CONTAINS(result.err, "is a link out of its framework");
  CHECK(ut::pathExists(xcDir() + "/" + other));
}

TEST("-create-xcframework copies a framework or module that is a link") {
  writeLibraries();
  writeSwiftModule("fw-ios/Dyn.framework/Modules/Dyn.swiftmodule", true);
  writeSwiftModule("elsewhere/Greet.swiftmodule", true);
  REQUIRE(ut::makeSymlink(xcDir() + "/fw-ios/Dyn.framework",
                          xcDir() + "/linked/Dyn.framework"));
  REQUIRE(ut::makeSymlink("../elsewhere/Greet.swiftmodule",
                          xcDir() + "/mac/Greet.swiftmodule"));
  REQUIRE(createXCFramework(createFramework("linked/Dyn.framework",
                                            "Dyn.xcframework"))
              .exitCode == 0);
  REQUIRE(createXCFramework(
              {"-library", "mac/libGreet.a", "-output", "Greet.xcframework"})
              .exitCode == 0);

  for (const std::string module :
       {"/Dyn.xcframework/ios-arm64/Dyn.framework/Modules/Dyn.swiftmodule",
        "/Greet.xcframework/macos-arm64_x86_64/Greet.swiftmodule"}) {
    ut::Context context(module);
    CHECK(ut::pathExists(xcDir() + module + "/arm64-apple-macos.swiftdoc"));
    CHECK(
        !ut::pathExists(xcDir() + module + "/arm64-apple-macos.swiftmodule"));
  }

  for (const std::string original :
       {"/fw-ios/Dyn.framework/Modules/Dyn.swiftmodule",
        "/elsewhere/Greet.swiftmodule"}) {
    ut::Context context(original);
    CHECK(
        ut::pathExists(xcDir() + original + "/arm64-apple-macos.swiftmodule"));
  }
}
