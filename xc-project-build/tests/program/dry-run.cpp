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


// -dry-run of the xc-project-build program: the planned steps of the targets in
// the order of their dependencies.

#include <string>

#include "harness/program.h"
#include "harness/sdk.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

ut::RunResult runIn(const std::string &project,
                    const std::vector<std::string> &args) {
  const std::string bin = harness::makeFakeSDKs();
  return harness::runProgram(args, harness::projectDir(project),
                             {"PATH=" + bin + ":/usr/bin:/bin"});
}

} // unnamed namespace

TEST("-dry-run of a static library") {
  const ut::RunResult result =
      runIn("static-lib", {"-dry-run", "-configuration", "Debug"});
  const std::string dir = harness::projectDir("static-lib");
  CHECK_EQ(result.exitCode, 0);
  CHECK_EQ(result.err, "");
  CHECK_CONTAINS(result.out, "Command line invocation:\n");
  CHECK_CONTAINS(result.out,
                 "\nCreateUniversalBinary " + dir +
                     "/build/Debug/libmylib.a normal arm64\\ x86_64 (in "
                     "target 'mylib' from project 'static-lib')\n"
                     "    cd " +
                     dir + "\n    xcrun lipo -create ");
  CHECK(!ut::pathExists(dir + "/build"));
}

TEST("libtool takes the static libraries of the Frameworks phase") {
  const ut::RunResult result =
      runIn("static-libs", {"-dry-run", "-target", "main", "-arch", "arm64"});
  const std::string dir = harness::projectDir("static-libs");
  CHECK_EQ(result.exitCode, 0);
  // As Xcode 27.3: after OTHER_LIBTOOLFLAGS, "lib*.a" as -l and another
  // name by path, the framework and the .tbd not at all, weak or not.
  CHECK_CONTAINS(result.out, "-no_warning_for_no_symbols -lutil " + dir +
                                 "/odd.a -dependency_info ");
  CHECK(result.out.find("CoreFoundation") == std::string::npos);
  CHECK(result.out.find("-lz ") == std::string::npos);
  CHECK(result.out.find("-weak") == std::string::npos);
  CHECK_CONTAINS(result.out, "warning: Product libmain.a cannot weak-link "
                             "static library libutil.a (in target 'main' from "
                             "project 'static-libs')\n");
}

TEST("the overlay needs a target of the build graph with a module") {
  // As Xcode 27.3: the frameworks of module-maps define modules, and "user"
  // does not depend on them.
  const auto overlays = [](const std::vector<std::string> &targets) {
    std::vector<std::string> args = {"-dry-run", "-arch", "arm64"};
    args.insert(args.end(), targets.begin(), targets.end());
    const ut::RunResult result = runIn("module-maps", args);
    CHECK_EQ(result.exitCode, 0);
    const size_t user = result.out.find("/user/main.c -o ");
    REQUIRE(user != std::string::npos);
    const size_t start = result.out.rfind("\n    xcrun clang ", user);
    return result.out.substr(start, user - start)
               .find(" -ivfsoverlay ") != std::string::npos;
  };

  CHECK(!overlays({"-target", "user"}));
  CHECK(overlays({"-alltargets"}));
}

TEST("-dry-run builds dependencies first") {
  const ut::RunResult result =
      runIn("model", {"-dry-run", "-target", "all", "ARCHS=x86_64"});
  CHECK_EQ(result.exitCode, 0);
  const size_t util = result.out.find("(in target 'util' from project");
  const size_t tool = result.out.find("(in target 'tool' from project");
  REQUIRE(util != std::string::npos);
  REQUIRE(tool != std::string::npos);
  CHECK(util < tool);
  CHECK_NOT_CONTAINS(result.out, "(in target 'all' from project");
}

TEST("-dry-run creates the products directory once") {
  const ut::RunResult result =
      runIn("model", {"-dry-run", "-target", "all", "ARCHS=x86_64"});
  CHECK_EQ(result.exitCode, 0);
  const std::string dir = harness::projectDir("model");
  const std::string step = "\nCreateBuildDirectory " + dir + "/build/Release\n"
                           "    cd " + dir + "/Model.xcodeproj\n"
                           "    builtin-create-build-directory " + dir +
                           "/build/Release\n";
  const size_t first = result.out.find(step);
  REQUIRE(first != std::string::npos);
  CHECK(result.out.find(step, first + 1) == std::string::npos);
  CHECK_NOT_CONTAINS(result.out, "CreateBuildDirectory " + dir +
                                     "/build/Release (in target");
}

TEST("an action that is not supported is an error") {
  const ut::RunResult result = runIn("tool", {"test"});
  CHECK_EQ(result.exitCode, 64);
  CHECK_EQ(result.err, "xc-project-build: error: the action 'test' is not "
                       "supported; only build, build-for-testing, "
                       "analyze, clean, install, installhdrs, installsrc "
                       "and archive are\n");

  const ut::RunResult linked = harness::runProgram(
      {"-project", "tool.xcodeproj", "test"}, harness::projectDir("tool"),
      {}, harness::linkPath());
  CHECK_EQ(linked.err, "xcodebuild: error: the action 'test' is not "
                       "supported; only build, build-for-testing, "
                       "analyze, clean, install, installhdrs, installsrc "
                       "and archive are\n");
}

TEST("an SDK given by its path is used by its path") {
  harness::makeFakeSDKs();
  const std::string sdk = ut::tmpDir() + "/other/MacOSX26.5.sdk";
  REQUIRE(ut::writeFile(sdk + "/SDKSettings.json",
                        "{\"CanonicalName\": \"macosx26.5\", "
                        "\"Version\": \"26.5\"}"));
  const ut::RunResult result = runIn(
      "tool", {"-dry-run", "-sdk", sdk, "-configuration", "Debug"});
  CHECK_EQ(result.exitCode, 0);
  CHECK_EQ(result.err, "");
  // "Build settings from command line" shows the name, as Apple's does.
  CHECK_CONTAINS(result.out, "    SDKROOT = macosx26.5\n");
  CHECK_CONTAINS(result.out, " -isysroot " + sdk + " ");
}

TEST("a dependency is built for the platform of its client if it allows") {
  // ALLOW_TARGET_PLATFORM_SPECIALIZATION: "Targets will build for the
  // platform of the active run destination, as well as the platforms of
  // any targets which depend on them" (Xcode build settings reference).
  const ut::RunResult result =
      runIn("specialize", {"-dry-run", "-target", "client"});
  const std::string dir = harness::projectDir("specialize");
  CHECK_EQ(result.exitCode, 0);
  CHECK_CONTAINS(result.out, "\nLibtool " + dir +
                                 "/build/Release-iphoneos/libmulti.a normal "
                                 "(in target 'multi' from project "
                                 "'specialize')\n");
  CHECK_CONTAINS(result.out, " -target arm64-apple-ios15.0 ");
  // single does not allow it and is built for macOS.
  CHECK_CONTAINS(result.out, "\nCreateUniversalBinary " + dir +
                                 "/build/Release/libsingle.a normal "
                                 "arm64\\ x86_64 (in target 'single' from "
                                 "project 'specialize')\n");
}

TEST("platform filters count for the platform that a target is built for") {
  // multi is a macOS target that is built for iOS for client. Its
  // dependencies for iOS count then, as with Xcode 27.3, not those for
  // macOS, also if one of these would close a cycle.
  const std::string dir = harness::copyProject("specialize");
  const std::string file = dir + "/specialize.xcodeproj/project.pbxproj";
  const std::string bin = harness::makeFakeSDKs();
  std::string text;
  REQUIRE(ut::readFile(file, text));

  const auto replace = [&text](const std::string &from, const std::string &to) {
    REQUIRE(text.find(from) != std::string::npos);
    text.replace(text.find(from), from.size(), to);
  };

  // client depends on multi only, and multi on single and on client.
  replace("\t\t\t\t01A870E012EE1049181C7700,\n", "");
  replace("\t\t\t\t77C2369F2F318F9B40C3A85B,\n", "");
  replace("name = multi;", "name = multi;\n\t\t\tdependencies = (A1, A2, );");
  replace("\t\t\tdependencies = (\n\t\t\t);\n\t\t\tname = multi;",
          "\t\t\tname = multi;");
  replace("/* Begin PBXTargetDependency section */\n",
          "/* Begin PBXTargetDependency section */\n"
          "A1 = {isa = PBXTargetDependency; target = 79E78D8C3DE873B6BAE9AC17; "
          "platformFilters = (SINGLE, ); };\n"
          "A2 = {isa = PBXTargetDependency; target = A30B28D6539ECB4EAAAAFA3F; "
          "platformFilters = (macos, ); };\n");

  const auto dryRun = [&](const std::string &filter) {
    std::string project = text;
    project.replace(project.find("SINGLE"), 6, filter);
    REQUIRE(ut::writeFile(file, project));
    return harness::runProgram({"-dry-run", "-target", "client"}, dir,
                               {"PATH=" + bin + ":/usr/bin:/bin"});
  };

  const ut::RunResult ios = dryRun("ios");
  CHECK_EQ(ios.exitCode, 0);
  CHECK_CONTAINS(ios.out, "single.c");

  const ut::RunResult macos = dryRun("macos");
  CHECK_EQ(macos.exitCode, 0);
  CHECK_CONTAINS(macos.out, "multi.c");
  CHECK_NOT_CONTAINS(macos.out, "single.c");
}

TEST("-dry-run of an object file links with -r") {
  const ut::RunResult result = runIn(
      "object-file", {"-dry-run", "-target", "use", "-arch", "arm64"});
  CHECK_EQ(result.exitCode, 0);
  const size_t link = result.out.find(" -r -isysroot ");
  REQUIRE(link != std::string::npos);
  const std::string command = result.out.substr(
      link, result.out.find('\n', link) - link);
  CHECK_CONTAINS(command, " -nostdlib -keep_private_externs ");
  CHECK_CONTAINS(command, "/mylib.o");
  CHECK(command.find(" -L") == std::string::npos);
  CHECK(command.find("-dead_strip") == std::string::npos);
  // The tool that depends on it has it in its list of objects.
  CHECK_CONTAINS(result.out, "/build/Release/mylib.o");
}

TEST("-showBuildSettings of an object file for iOS") {
  const ut::RunResult result = runIn(
      "object-file", {"-showBuildSettings", "-target", "mylib", "-sdk",
                      "iphoneos"});
  CHECK_EQ(result.exitCode, 0);
  CHECK_CONTAINS(result.out, "    DEAD_CODE_STRIPPING = NO\n");
  CHECK_CONTAINS(result.out, "    EXECUTABLE_NAME = mylib.o\n");
  CHECK_CONTAINS(result.out, "    SKIP_INSTALL = YES\n");
  CHECK_CONTAINS(result.out, "    CODE_SIGNING_ALLOWED = NO\n");
}
