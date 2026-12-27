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

// Builds of targets that use XCFrameworks. The steps and messages are those
// of Xcode 27.3.

#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>

#include <pwd.h>
#include <sys/stat.h>
#include <unistd.h>

#include "common/base/platform/tree.h"
#include "common/base/util/file.h"
#include "harness/program.h"
#include "harness/toolchain.h"
#include "harness/xcframework.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

using harness::createXCFramework;
using harness::createXCFrameworks;

namespace {

// The project with its XCFrameworks; returns its directory.
std::string writeProject() {
  const std::string project = harness::copyProject("xcframeworks");
  createXCFrameworks(project + "/Libs");
  return project;
}

ut::RunResult build(const std::string &project,
                    const std::vector<std::string> &args) {
  const std::string bin = harness::makeFakeToolchain();
  std::vector<std::string> all = {"-derivedDataPath", ut::tmpDir() + "/dd"};
  all.insert(all.end(), args.begin(), args.end());
  // INSTALL_OWNER is $(USER).
  const struct passwd *user = getpwuid(getuid());
  REQUIRE(user);
  return harness::runProgram(all, project,
                             {"PATH=" + bin + ":/usr/bin:/bin",
                              std::string("USER=") + user->pw_name});
}

// The files and links below a directory, sorted.
std::vector<std::string> listFiles(const std::string &dir) {
  struct Visitor : platform::TreeVisitor {
    Action entry(const platform::TreeEntry &entry) override {
      if (entry.type != platform::FILE_DIRECTORY)
        files.push_back(entry.path);

      return CONTINUE;
    }

    std::vector<std::string> files;
  } visitor;
  std::string error;
  REQUIRE(platform::walkTree(dir, visitor, error));
  std::sort(visitor.files.begin(), visitor.files.end());
  return visitor.files;
}

} // unnamed namespace

TEST("a build takes the libraries of the platform") {
  const std::string project = writeProject();
  const ut::RunResult result =
      build(project, {"-scheme", "App", "ARCHS=arm64"});
  CHECK_EQ(result.exitCode, 0);
  const std::string products = ut::tmpDir() + "/dd/Build/Products/Debug";
  CHECK_CONTAINS(result.out, "ProcessXCFramework " + project +
                                 "/Libs/Greet.xcframework " + products +
                                 "/libGreet.a macos\n");
  CHECK_CONTAINS(result.out, "--library-identifier macos-arm64_x86_64");
  CHECK_CONTAINS(result.out, "-lGreet -lPlain -framework Dyn");
  CHECK(ut::pathExists(products + "/libGreet.a"));
  CHECK(ut::pathExists(products + "/include/greet.h"));
  CHECK(ut::pathExists(products + "/include/plain.h"));
  CHECK(ut::pathExists(products + "/Dyn.framework/Headers/Dyn.h"));
  CHECK(ut::pathExists(products + "/Dyn.framework.dSYM/Contents/Info.plist"));
  const std::string frameworks = products + "/App.app/Contents/Frameworks";
  CHECK(ut::pathExists(frameworks + "/libPlain.dylib"));
  CHECK(ut::pathExists(frameworks + "/Dyn.framework/Versions/A/Dyn"));
  CHECK(!ut::pathExists(frameworks + "/Dyn.framework/Versions/A/Headers"));
  CHECK(!ut::pathExists(frameworks + "/libGreet.a"));
  // The embedded libraries are signed.
  CHECK_CONTAINS(result.out, "codesign --force --sign - "
                             "--timestamp\\=none "
                             "--preserve-metadata\\=identifier,entitlements,"
                             "flags --generate-entitlement-der "
               "--strip-disallowed-xattrs " +
                                 frameworks + "/libPlain.dylib\n");

  // Only the embedded copies are stripped, not what is linked or the
  // libraries in the XCFrameworks.
  const std::string stripped = harness::readToolLog("strip");
  CHECK_CONTAINS(stripped, frameworks + "/libPlain.dylib\n");
  CHECK_CONTAINS(stripped, frameworks + "/Dyn.framework/Versions/A/Dyn\n");
  CHECK_NOT_CONTAINS(stripped, project + "/Libs");
  CHECK_NOT_CONTAINS(stripped, products + "/lib");
  CHECK_NOT_CONTAINS(stripped, products + "/Dyn.framework");

  // The XCFrameworks are not copied again.
  const ut::RunResult again = build(project, {"-scheme", "App", "ARCHS=arm64"});
  CHECK_EQ(again.exitCode, 0);
  CHECK_NOT_CONTAINS(again.out, "ProcessXCFramework");
}

TEST("a library without an architecture gives Xcode's note") {
  const std::string project = writeProject();
  const ut::RunResult result =
      build(project, {"-scheme", "App", "-dry-run", "ARCHS=arm64 x86_64"});
  CHECK_EQ(result.exitCode, 0);
  CHECK_CONTAINS(result.out, "note: '" + project +
                                 "/Libs/Plain.xcframework' is missing "
                                 "architecture(s) required by this target "
                                 "(x86_64), but may still be "
                                 "link-compatible. (in target 'App'");
}

TEST("an XCFramework without a library for the platform is an error") {
  const std::string project = writeProject();
  const std::string plain = project + "/Libs/Plain.xcframework";
  ut::removeAll(plain);
  CHECK_EQ(createXCFramework(
               {"-library", "dylib-mac/libPlain.dylib", "-output", plain})
               .exitCode,
           0);
  const ut::RunResult result = build(
      project, {"-scheme", "Phone", "-destination", "generic/platform=iOS"});
  CHECK_EQ(result.exitCode, 65);
  const std::string message = "error: While building for iOS, no library for "
                              "this platform was found in '" +
                              plain + "'.";
  CHECK_CONTAINS(result.out, message);
  // Once, although two phases name the XCFramework.
  CHECK_EQ(result.out.find(message), result.out.rfind(message));
}

TEST("install and archive take only the embedded libraries") {
  const std::string project = writeProject();
  const std::string dst = ut::tmpDir() + "/dst";
  const std::string app = "Applications/App.app/Contents/";
  const std::vector<std::string> installed = {
      app + "Frameworks/Dyn.framework/Dyn",
      app + "Frameworks/Dyn.framework/Versions/A/Dyn",
      app + "Frameworks/Dyn.framework/Versions/Current",
      app + "Frameworks/libPlain.dylib",
      app + "Info.plist",
      app + "MacOS/App",
      app + "PkgInfo"};

  ut::RunResult result = build(
      project, {"-scheme", "App", "ARCHS=arm64", "DSTROOT=" + dst, "install"});
  CHECK_EQ(result.exitCode, 0);
  // The static library, the headers and the debug symbols are only in the
  // directory of the products.
  CHECK(listFiles(dst) == installed);
  const std::string products =
      ut::tmpDir() + "/dd/Build/Intermediates.noindex/ArchiveIntermediates/"
                     "App/BuildProductsPath/Release";
  CHECK_CONTAINS(result.out, "ProcessXCFramework " + project +
                                 "/Libs/Greet.xcframework " + products +
                                 "/libGreet.a macos\n");
  CHECK(ut::pathExists(products + "/libGreet.a"));
  CHECK(ut::pathExists(products + "/include/greet.h"));
  CHECK(ut::pathExists(products + "/Dyn.framework.dSYM/Contents/Info.plist"));
  CHECK_CONTAINS(result.out, "flags --generate-entitlement-der "
               "--strip-disallowed-xattrs " + dst + "/" +
                                 app + "Frameworks/libPlain.dylib\n");

  const std::string archive = ut::tmpDir() + "/App.xcarchive";
  result = build(project, {"-scheme", "App", "ARCHS=arm64", "-archivePath",
                           archive, "archive"});
  CHECK_EQ(result.exitCode, 0);
  CHECK(listFiles(archive + "/Products") == installed);
}

TEST("a Mac Catalyst build takes the libraries of Mac Catalyst") {
  const std::string project = writeProject();
  const std::vector<std::string> args = {
      "-scheme", "Phone", "-destination",
      "generic/platform=macOS,variant=Mac Catalyst",
      "SUPPORTS_MACCATALYST=YES", "ARCHS=arm64"};

  // The libraries for iOS and macOS do not do.
  const ut::RunResult without = build(project, args);
  CHECK_EQ(without.exitCode, 65);
  CHECK_CONTAINS(without.out, "error: While building for Mac Catalyst, no "
                              "library for this platform was found in '" +
                                  project + "/Libs/Plain.xcframework'.");

  // Make the XCFrameworks again with libraries for Mac Catalyst (platform 6).
  harness::writeInput("cat/libGreet.a",
                      harness::makeLibrary(harness::CPUARM64, 6));
  harness::writeInput(
      "dylib-cat/libPlain.dylib",
      harness::makeMachO(harness::CPUARM64, 6, harness::FileDylib));
  harness::writeInput(
      "fw-cat/Dyn.framework/Dyn",
      harness::makeMachO(harness::CPUARM64, 6, harness::FileDylib));
  const std::string libs = project + "/Libs/";
  const std::vector<std::vector<std::string>> frameworks = {
      {"-library", "cat/libGreet.a", "-output", libs + "Greet.xcframework"},
      {"-library", "dylib-cat/libPlain.dylib", "-output",
       libs + "Plain.xcframework"},
      {"-framework", "fw-cat/Dyn.framework", "-output",
       libs + "Dyn.xcframework"}};

  for (const std::vector<std::string> &framework : frameworks) {
    ut::removeAll(framework.back());
    CHECK_EQ(createXCFramework(framework).exitCode, 0);
  }

  const ut::RunResult result = build(project, args);
  CHECK_EQ(result.exitCode, 0);
  CHECK_CONTAINS(result.out, "--library-identifier ios-arm64-maccatalyst");
  CHECK_CONTAINS(result.out, "/Build/Products/Debug-maccatalyst/");
}

// Xcode 27.3 takes every .swiftmodule directory next to a library.
TEST("a build takes the Swift modules of a library in an XCFramework") {
  const std::string project = writeProject();
  const std::string dir =
      project + "/Libs/Greet.xcframework/macos-arm64_x86_64/";
  const std::string file = "Greet.swiftmodule/arm64-apple-macos.swiftinterface";
  REQUIRE(util::makeDirectories(dir + "Greet.swiftmodule/Project"));
  REQUIRE(ut::writeFile(dir + file, "// interface\n"));
  REQUIRE(ut::writeFile(dir + "Greet.swiftmodule/Project/a.swiftsourceinfo",
                        "info\n"));
  const std::vector<std::string> args = {"-scheme", "App", "ARCHS=arm64"};
  ut::RunResult result = build(project, args);
  CHECK_EQ(result.err, "");
  REQUIRE(result.exitCode == 0);
  const std::string products = ut::tmpDir() + "/dd/Build/Products/Debug/";
  CHECK(util::isRegularFile(products + file));
  CHECK(util::isRegularFile(
      products + "Greet.swiftmodule/Project/a.swiftsourceinfo"));

  // A file that the XCFramework no longer has goes away.
  REQUIRE(util::removeTree(dir + "Greet.swiftmodule/Project"));
  REQUIRE(ut::writeFile(dir + file, "// changed\n"));
  result = build(project, args);
  REQUIRE(result.exitCode == 0);
  CHECK_CONTAINS(result.out, "ProcessXCFramework");
  CHECK(!util::pathExists(products + "Greet.swiftmodule/Project"));
}

namespace {

const char *const Slice = "/macos-arm64_x86_64/";
// Plain has no x86_64 slice for macOS.
const char *const ArmSlice = "/macos-arm64/";

// Writes a file of a module into an XCFramework of the project.
void writeModuleFile(const std::string &project, const std::string &framework,
                     const std::string &file, const char *slice = Slice) {
  const std::string path =
      project + "/Libs/" + framework + ".xcframework" + slice + file;
  REQUIRE(util::makeDirectories(util::getDirName(path)));
  REQUIRE(ut::writeFile(path, "// interface\n"));
}

} // unnamed namespace

TEST("processing an XCFramework removes only files that it copied") {
  const std::string project = writeProject();
  const std::string arm = "arm64-apple-macos.swiftinterface";
  writeModuleFile(project, "Greet", "Old.swiftmodule/" + arm);
  writeModuleFile(project, "Greet", "Kept.swiftmodule/" + arm);
  const std::vector<std::string> args = {"-scheme", "App", "ARCHS=arm64"};
  REQUIRE(build(project, args).exitCode == 0);
  const std::string products = ut::tmpDir() + "/dd/Build/Products/Debug/";

  // A file of somebody else in a module that the XCFramework has, too.
  const std::string other =
      products + "Kept.swiftmodule/x86_64-apple-macos.swiftmodule";
  REQUIRE(ut::writeFile(other, "other\n"));

  // The module has a new name in the updated XCFramework.
  const std::string slice = project + "/Libs/Greet.xcframework" + Slice;
  REQUIRE(util::removeTree(slice + "Old.swiftmodule"));
  writeModuleFile(project, "Greet", "New.swiftmodule/" + arm);
  writeModuleFile(project, "Greet", "Kept.swiftmodule/" + arm + "2");
  const ut::RunResult result = build(project, args);
  CHECK_EQ(result.err, "");
  REQUIRE(result.exitCode == 0);
  CHECK(util::isRegularFile(other));
  CHECK(util::isRegularFile(products + "New.swiftmodule/" + arm));
  CHECK(!util::pathExists(products + "Old.swiftmodule"));
}

TEST("two XCFrameworks with one Swift module are an error") {
  const std::string project = writeProject();
  writeModuleFile(project, "Greet", "Same.swiftmodule/a.swiftinterface");
  writeModuleFile(project, "Plain", "Same.swiftmodule/b.swiftinterface",
                  ArmSlice);
  const ut::RunResult result =
      build(project, {"-scheme", "App", "ARCHS=arm64"});
  CHECK_EQ(result.exitCode, 65);
  const std::string dir =
      ut::tmpDir() + "/dd/Build/Products/Debug/Same.swiftmodule";
  CHECK_CONTAINS(result.out,
                 "error: Multiple commands produce '" + dir + "': ");
}

// The errors are steps, too, and more than the plan has room for.
TEST("two XCFrameworks with many equal files are an error") {
  const std::string project = writeProject();

  for (int i = 0; i < 100; ++i) {
    const std::string file =
        "Same.swiftmodule/" + std::to_string(i) + ".swiftinterface";
    writeModuleFile(project, "Greet", file);
    writeModuleFile(project, "Plain", file, ArmSlice);
  }

  const ut::RunResult result =
      build(project, {"-scheme", "App", "ARCHS=arm64"});
  CHECK_EQ(result.err, "** BUILD FAILED **\n\n");
  CHECK_EQ(result.exitCode, 65);
  CHECK_CONTAINS(result.out, "error: Multiple commands produce '" +
                                 ut::tmpDir() +
                                 "/dd/Build/Products/Debug/Same.swiftmodule'");
}

TEST("processing an XCFramework reports what it cannot list or remove") {
  const std::string project = writeProject();
  const std::vector<std::string> args = {"-scheme", "App", "ARCHS=arm64"};
  const std::string slice = project + "/Libs/Greet.xcframework" + Slice;
  REQUIRE(chmod(slice.c_str(), 0111) == 0);
  ut::RunResult result = build(project, args);
  chmod(slice.c_str(), 0755);
  CHECK_EQ(result.exitCode, 65);
  CHECK_CONTAINS(result.out + result.err, "unable to list '");

  REQUIRE(build(project, args).exitCode == 0);
  const std::string framework =
      ut::tmpDir() + "/dd/Build/Products/Debug/Dyn.framework";
  writeModuleFile(project, "Dyn", "Dyn.framework/Versions/A/added",
                  ArmSlice);
  REQUIRE(chmod(framework.c_str(), 0555) == 0);
  result = build(project, args);
  chmod(framework.c_str(), 0755);
  CHECK_EQ(result.exitCode, 65);
  CHECK_CONTAINS(result.out + result.err,
                 "unable to remove '" + framework + "'");
}

// Nothing outside the directory of the products is removed, and nothing of
// others in a shared directory below it.
TEST("processing an XCFramework does not follow links") {
  const std::string project = writeProject();
  writeModuleFile(project, "Greet", "Greet.swiftmodule/a.swiftinterface");
  const std::vector<std::string> args = {"-scheme", "App", "ARCHS=arm64"};
  const std::string products = ut::tmpDir() + "/dd/Build/Products/Debug";
  const std::string outside = ut::tmpDir() + "/outside";
  REQUIRE(util::makeDirectories(outside));
  REQUIRE(ut::writeFile(outside + "/a.swiftinterface", "outside\n"));
  REQUIRE(util::makeDirectories(products));
  REQUIRE(ut::makeSymlink(outside, products + "/Greet.swiftmodule"));
  ut::RunResult result = build(project, args);
  CHECK_EQ(result.exitCode, 65);
  CHECK_CONTAINS(result.out + result.err,
                 "'" + products + "/Greet.swiftmodule' is a link, so ");
  std::string content;
  REQUIRE(ut::readFile(outside + "/a.swiftinterface", content));
  CHECK_EQ(content, "outside\n");

  // A module or a headers directory that is a link in the XCFramework is
  // copied as a directory, into what is there.
  const std::string slice = project + "/Libs/Greet.xcframework" + Slice;
  REQUIRE(util::removeTree(products));
  REQUIRE(std::rename((slice + "Greet.swiftmodule").c_str(),
                      (slice + "Real").c_str()) == 0);
  REQUIRE(ut::makeSymlink("Real", slice + "Greet.swiftmodule"));
  REQUIRE(std::rename((slice + "Headers").c_str(),
                      (slice + "RealHeaders").c_str()) == 0);
  REQUIRE(ut::makeSymlink("RealHeaders", slice + "Headers"));
  REQUIRE(util::makeDirectories(products + "/Greet.swiftmodule"));
  REQUIRE(util::makeDirectories(products + "/include"));
  REQUIRE(ut::writeFile(products + "/Greet.swiftmodule/other", "other\n"));
  REQUIRE(ut::writeFile(products + "/include/other.h", "other\n"));
  result = build(project, args);
  CHECK_EQ(result.err, "");
  REQUIRE(result.exitCode == 0);
  CHECK(util::isRegularFile(products + "/Greet.swiftmodule/other"));
  CHECK(util::isRegularFile(products + "/include/other.h"));
  CHECK(util::isRegularFile(products + "/Greet.swiftmodule/a.swiftinterface"));
  CHECK(!util::isSymlink(products + "/include"));
}

// The directory of the products itself can be reached through a link.
TEST("processing an XCFramework into a linked products directory") {
  const std::string project = writeProject();
  REQUIRE(util::makeDirectories(ut::tmpDir() + "/real"));
  REQUIRE(ut::makeSymlink(ut::tmpDir() + "/real", ut::tmpDir() + "/dd"));
  CHECK_EQ(build(project, {"-scheme", "App", "ARCHS=arm64"}).exitCode, 0);
}
