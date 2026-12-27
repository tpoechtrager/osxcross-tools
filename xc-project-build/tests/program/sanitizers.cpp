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

// -enableAddressSanitizer and the other sanitizer options. The precedence
// was measured with Apple's xcodebuild 27.3.

#include <string>
#include <vector>

#include <unistd.h>

#include "harness/program.h"
#include "harness/sdk.h"
#include "harness/toolchain.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

ut::RunResult build(std::vector<std::string> args) {
  args.insert(args.begin(), {"-project", "tool.xcodeproj", "-dry-run"});
  return harness::runProgram(args, harness::projectDir("tool"),
                             {"PATH=" + harness::makeFakeSDKs() +
                              ":/usr/bin:/bin"});
}

// The files in the Frameworks folders of the products of the project
// extensions, after a build with these arguments.
struct Extensions {
  Extensions()
      : dir(harness::copyProject("extensions")),
        bin(harness::makeFakeToolchain()),
        resources(ut::tmpDir() + "/resources") {
    for (const char *name : {"asan", "tsan", "ubsan"}) {
      REQUIRE(ut::writeFile(resources + "/lib/darwin/libclang_rt." + name +
                                "_osx_dynamic.dylib",
                            name, 0755));
    }
  }

  ut::RunResult build(std::vector<std::string> args, bool libraries = true) {
    args.insert(args.begin(),
                {"-project", "extensions.xcodeproj", "-alltargets"});
    std::vector<std::string> env = {"PATH=" + bin + ":/usr/bin:/bin"};

    if (libraries)
      env.push_back("FAKE_RESOURCES=" + resources);

    return harness::runProgram(args, dir, env);
  }

  bool exists(const std::string &path) const {
    return ut::pathExists(dir + "/build/Release/" + path);
  }

  std::string dir, bin, resources;
};

bool has(const ut::RunResult &result, const std::string &text) {
  return result.out.find(text) != std::string::npos;
}

} // unnamed namespace

TEST("sanitizers: the options turn them on") {
  const ut::RunResult result =
      build({"-enableAddressSanitizer", "YES",
             "-enableUndefinedBehaviorSanitizer", "yes"});
  CHECK_EQ(result.exitCode, 0);
  CHECK(has(result, "-fsanitize\\=address"));
  CHECK(has(result, "-fsanitize\\=undefined"));
  CHECK(!has(result, "-fsanitize\\=thread"));
  CHECK(has(result, "Objects-normal-asan-ubsan"));

  CHECK(has(build({"-enableThreadSanitizer", "YES"}),
            "-fsanitize\\=thread"));
}

TEST("sanitizers: a setting of the command line and -xcconfig wins") {
  CHECK(!has(build({"-enableAddressSanitizer", "YES",
                    "ENABLE_ADDRESS_SANITIZER=NO"}),
             "-fsanitize"));
  CHECK(has(build({"-enableAddressSanitizer", "NO",
                   "ENABLE_ADDRESS_SANITIZER=YES"}),
            "-fsanitize\\=address"));

  const std::string file = ut::tmpDir() + "/asan.xcconfig";
  REQUIRE(ut::writeFile(file, "ENABLE_ADDRESS_SANITIZER = YES\n"));
  CHECK(has(build({"-xcconfig", file, "-enableAddressSanitizer", "NO"}),
            "-fsanitize\\=address"));
}

TEST("sanitizers: an option overrides the project") {
  const std::string dir = harness::copyProject("tool");
  const std::string project = dir + "/tool.xcodeproj/project.pbxproj";
  std::string text;
  REQUIRE(ut::readFile(project, text));

  for (size_t at = 0;
       (at = text.find("buildSettings = {", at)) != std::string::npos;
       at += 1)
    text.insert(at + 17, " ENABLE_ADDRESS_SANITIZER = YES;");

  REQUIRE(ut::writeFile(project, text));
  const std::vector<std::string> env = {"PATH=" + harness::makeFakeSDKs() +
                                        ":/usr/bin:/bin"};
  const std::vector<std::string> args = {"-project", "tool.xcodeproj",
                                         "-dry-run"};
  CHECK(has(harness::runProgram(args, dir, env), "-fsanitize\\=address"));

  std::vector<std::string> off = args;
  off.insert(off.end(), {"-enableAddressSanitizer", "NO"});
  CHECK(!has(harness::runProgram(off, dir, env), "-fsanitize"));
}

TEST("sanitizers: -showBuildSettings does not show the options") {
  const ut::RunResult result = harness::runProgram(
      {"-project", "tool.xcodeproj", "-showBuildSettings",
       "-enableAddressSanitizer", "YES"},
      harness::projectDir("tool"),
      {"PATH=" + harness::makeFakeSDKs() + ":/usr/bin:/bin"});
  CHECK_EQ(result.exitCode, 0);
  CHECK(!has(result, "ENABLE_ADDRESS_SANITIZER = YES"));
}

TEST("sanitizers: an argument other than YES and NO") {
  const ut::RunResult result = build({"-enableThreadSanitizer", "foo"});
  CHECK_EQ(result.exitCode, 64);
  CHECK_CONTAINS(result.err, "xcodebuild: error: The flag "
                             "-threadSanitizerEnabled must be supplied with "
                             "an argument YES or NO");

  const ut::RunResult missing = build({"-enableAddressSanitizer"});
  CHECK_EQ(missing.exitCode, 64);
  CHECK_CONTAINS(missing.err,
                 "option '-enableAddressSanitizer' requires an argument");
}

TEST("sanitizers: apps and extensions get the libraries, signed") {
  Extensions project;
  const ut::RunResult result = project.build(
      {"-enableAddressSanitizer", "YES", "-enableUndefinedBehaviorSanitizer",
       "YES"});
  CHECK_EQ(result.exitCode, 0);

  for (const char *product : {"Host.app", "Share.appex", "Worker.xpc"}) {
    ut::Context context(product);
    const std::string frameworks =
        std::string(product) + "/Contents/Frameworks/libclang_rt.";
    CHECK(project.exists(frameworks + "asan_osx_dynamic.dylib"));
    CHECK(project.exists(frameworks + "ubsan_osx_dynamic.dylib"));
    CHECK(!project.exists(frameworks + "tsan_osx_dynamic.dylib"));
    CHECK_CONTAINS(harness::readToolLog("codesign"),
                   "--preserve-metadata=identifier,entitlements,flags "
                   "--generate-entitlement-der "
               "--strip-disallowed-xattrs " +
                       project.dir + "/build/Release/" + frameworks +
                       "asan_osx_dynamic.dylib\n");
  }

  // Only the app gets an rpath, once in each of its links.
  int appLinks = 0;

  for (const std::string &line :
       ut::splitLines(harness::readToolLog("clang"))) {
    if (line.find("-rpath") == std::string::npos)
      continue;

    ++appLinks;
    CHECK_CONTAINS(line, "-rpath -Xlinker @executable_path/../Frameworks ");
    CHECK_EQ(line.find("-rpath"), line.rfind("-rpath"));
    CHECK_CONTAINS(line, "/Binary/Host");
  }

  CHECK(appLinks > 0);
}

TEST("sanitizers: a build without them removes the libraries") {
  Extensions project;
  const std::string library =
      "Host.app/Contents/Frameworks/libclang_rt.tsan_osx_dynamic.dylib";
  CHECK_EQ(project.build({"-enableThreadSanitizer", "YES"}).exitCode, 0);
  CHECK(project.exists(library));
  CHECK_EQ(project.build({}).exitCode, 0);
  CHECK(!project.exists(library));
}

TEST("sanitizers: a compiler without the library fails the build") {
  Extensions project;
  const ut::RunResult result =
      project.build({"-enableAddressSanitizer", "YES"}, /*libraries=*/false);
  CHECK_EQ(result.exitCode, 65);
  CHECK_CONTAINS(result.out,
                 "error: the compiler has no "
                 "libclang_rt.asan_osx_dynamic.dylib");
}

TEST("sanitizers: an option that the linker does not take is left out") {
  const std::string dir = harness::copyProject("tool");
  const std::string bin = harness::makeFakeToolchain();
  const std::vector<std::string> build = {"-project", "tool.xcodeproj",
                                          "-target", "tool"};
  std::vector<std::string> env = {"PATH=" + bin + ":/usr/bin:/bin"};
  CHECK_EQ(harness::runProgram(build, dir, env).exitCode, 0);
  CHECK_CONTAINS(harness::readToolLog("clang"),
                 "-Xlinker -no_warn_duplicate_libraries");
  CHECK_CONTAINS(harness::readToolLog("clang"), "-Xlinker -reproducible");

  // Such as ld64 711. Changed commands link again.
  env.push_back("FAKE_LD_REJECTS=-reproducible -no_warn_duplicate_libraries");
  const std::string before = harness::readToolLog("clang");
  CHECK_EQ(harness::runProgram(build, dir, env).exitCode, 0);
  const std::string links =
      harness::readToolLog("clang").substr(before.size());
  CHECK_CONTAINS(links, "-o ");
  CHECK_NOT_CONTAINS(links, "-reproducible");
  CHECK_NOT_CONTAINS(links, "duplicate_libraries");
}

TEST("sanitizers: a directory in the place of a library is kept") {
  Extensions project;
  const std::string library =
      "Host.app/Contents/Frameworks/libclang_rt.tsan_osx_dynamic.dylib";
  const std::string path = project.dir + "/build/Release/" + library;
  CHECK_EQ(project.build({"-enableThreadSanitizer", "YES"}).exitCode, 0);
  REQUIRE(unlink(path.c_str()) == 0);
  REQUIRE(ut::writeFile(path + "/mine", "mine"));
  project.build({});
  CHECK(project.exists(library + "/mine"));
}
