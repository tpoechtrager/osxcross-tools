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


// Builds with the program and the fake tools of harness/toolchain.h. The
// kinds and titles of the steps and the result lines follow the logs of
// Apple's xcodebuild 26.6.

#include <ctime>
#include <string>
#include <vector>

#include <fcntl.h>
#include <sys/stat.h>

#include "common/base/util/file.h"
#include "harness/program.h"
#include "harness/toolchain.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

// Builds the copy of a project in dir with the fake tools.
ut::RunResult build(const std::string &dir,
                    const std::vector<std::string> &args,
                    const std::vector<std::string> &env =
                        std::vector<std::string>()) {
  std::vector<std::string> environment = {
      "PATH=" + harness::makeFakeToolchain() + ":/usr/bin:/bin"};
  environment.insert(environment.end(), env.begin(), env.end());
  return harness::runProgram(args, dir, environment);
}

// Sets the modification time of a file into the future, as an edit after
// the build would.
void touchLater(const std::string &path) {
  struct timespec times[2];
  times[0].tv_sec = times[1].tv_sec = time(nullptr) + 100;
  times[0].tv_nsec = times[1].tv_nsec = 0;
  REQUIRE(utimensat(AT_FDCWD, path.c_str(), times, 0) == 0);
}

// The kinds of the steps that ran, in the order of the log.
std::string getKinds(const std::string &log) {
  std::string kinds;
  size_t start = 0;

  while (start < log.size()) {
    size_t end = log.find('\n', start);

    if (end == std::string::npos)
      end = log.size();

    const std::string line = log.substr(start, end - start);

    if (line.find(" (in target '") != std::string::npos &&
        line[0] != '\t' && line[0] != ' ')
      kinds += (kinds.empty() ? "" : ",") + line.substr(0, line.find(' '));

    start = end + 1;
  }

  return kinds;
}

} // unnamed namespace

TEST("a tool is built, signed, and not built again") {
  const std::string dir = harness::copyProject("tool");
  ut::RunResult result =
      build(dir, {"-alltargets", "-configuration", "Debug", "ARCHS=x86_64"});
  CHECK_EQ(result.err, "");
  REQUIRE(result.exitCode == 0);
  CHECK_EQ(getKinds(result.out),
           "WriteAuxiliaryFile,WriteAuxiliaryFile,WriteAuxiliaryFile,"
           "WriteAuxiliaryFile,WriteAuxiliaryFile,WriteAuxiliaryFile,"
           "WriteAuxiliaryFile,ProcessProductPackaging,WriteAuxiliaryFile,"
           "CompileC,Ld,CodeSign");
  CHECK_CONTAINS(result.out, "\nCreateBuildDirectory " + dir +
                                 "/build/Debug\n    cd " + dir +
                                 "/tool.xcodeproj\n");
  CHECK(result.out.size() > 23 &&
        result.out.substr(result.out.size() - 23) ==
            "** BUILD SUCCEEDED **\n\n");
  CHECK(util::isRegularFile(dir + "/build/Debug/tool"));
  CHECK(util::isRegularFile(dir + "/build/tool.build/Debug/tool.build/"
                                  "tool.xcent"));
  CHECK(util::isRegularFile(dir + "/build/XCBuildData/"
                                  "osxcross-build-state.txt"));
  CHECK_EQ(harness::readToolLog("codesign"),
           "codesign --force --sign - --entitlements " + dir +
               "/build/tool.build/Debug/tool.build/tool.xcent "
               "--timestamp=none --generate-entitlement-der " +
               dir + "/build/Debug/tool\n");

  // Nothing has changed: no step runs, as in Apple's second build.
  const std::string calls = harness::readToolLog("");
  result =
      build(dir, {"-alltargets", "-configuration", "Debug", "ARCHS=x86_64"});
  REQUIRE(result.exitCode == 0);
  CHECK_EQ(getKinds(result.out), "");
  CHECK_CONTAINS(result.out, "\n** BUILD SUCCEEDED **\n\n");
  CHECK_EQ(harness::readToolLog(""), calls);
}

TEST("a changed source, header or command line builds again") {
  const std::string dir = harness::copyProject("tool");
  const std::string header = dir + "/extra.h";
  REQUIRE(ut::writeFile(header, "#define X 1\n"));
  const std::vector<std::string> args = {"-alltargets", "-configuration",
                                         "Debug", "ARCHS=x86_64"};
  const std::vector<std::string> env = {"FAKE_HEADER=" + header};
  REQUIRE(build(dir, args, env).exitCode == 0);

  touchLater(dir + "/main.c");
  ut::RunResult result = build(dir, args, env);
  REQUIRE(result.exitCode == 0);
  CHECK_EQ(getKinds(result.out), "CompileC,Ld,CodeSign");

  // The header is in the .d file of the compiler.
  touchLater(header);
  result = build(dir, args, env);
  CHECK_EQ(getKinds(result.out), "CompileC,Ld,CodeSign");
  CHECK_EQ(getKinds(build(dir, args, env).out), "");

  std::vector<std::string> optimized = args;
  optimized.push_back("GCC_OPTIMIZATION_LEVEL=1");
  result = build(dir, optimized, env);
  CHECK_EQ(getKinds(result.out), "CompileC,Ld,CodeSign");
  CHECK_CONTAINS(result.out, " -O1 ");
}

TEST("another compiler builds again") {
  const std::string dir = harness::copyProject("tool");
  const std::vector<std::string> args = {"-alltargets", "-configuration",
                                         "Debug", "ARCHS=x86_64"};
  REQUIRE(build(dir, args).exitCode == 0);
  CHECK_EQ(getKinds(build(dir, args, {"FAKE_VERSION=2"}).out),
           "CompileC,Ld,CodeSign");
}

TEST("an output that is removed is made again") {
  const std::string dir = harness::copyProject("tool");
  const std::vector<std::string> args = {"-alltargets", "ARCHS=x86_64"};
  REQUIRE(build(dir, args).exitCode == 0);
  REQUIRE(util::removeTree(dir + "/build/Release/tool"));
  const ut::RunResult result = build(dir, args);
  CHECK_EQ(getKinds(result.out), "Ld,GenerateDSYMFile,CodeSign");
  CHECK(util::isRegularFile(dir + "/build/Release/tool"));
}

// Apple's log of a failed link of the settings-order project.
TEST("a failed step fails the build") {
  const std::string dir = harness::copyProject("tool");
  const ut::RunResult result =
      build(dir, {"-alltargets", "-configuration", "Debug", "ARCHS=x86_64"},
            {"FAKE_FAIL=main.c"});
  CHECK_EQ(result.exitCode, 65);
  CHECK_CONTAINS(result.out, "main.c:1:1: error: fake failure\n\n");
  // Apple's xcodebuild prints the result to stderr (measured with m3-err).
  CHECK_CONTAINS(result.err,
                 "** BUILD FAILED **\n\n\nThe following build commands "
                 "failed:\n\tCompileC " +
                     dir + "/build/tool.build/Debug/tool.build/"
                           "Objects-normal/x86_64/main.o " +
                     dir + "/main.c normal x86_64 c com.apple.compilers."
                           "llvm.clang.1_0.compiler (in target 'tool' from "
                           "project 'tool')\n(1 failure)\n");
  CHECK_EQ(getKinds(result.out).find("Ld"), std::string::npos);
  CHECK(!util::pathExists(dir + "/build/Debug/tool"));
}

TEST("a device build that cannot be signed does not start") {
  // Measured with the tool project and -sdk iphoneos: without a team, and
  // ad hoc. Nothing runs; the error is on stdout, the result on stderr.
  const std::string dir = harness::copyProject("tool");
  ut::RunResult result =
      build(dir, {"-alltargets", "-sdk", "iphoneos", "ARCHS=arm64"});
  CHECK_EQ(result.exitCode, 65);
  CHECK_CONTAINS(result.out,
                 dir + "/tool.xcodeproj: error: Signing for \"tool\" "
                       "requires a development team. Select a development "
                       "team in the Signing & Capabilities editor. (in "
                       "target 'tool' from project 'tool')\n");
  CHECK_EQ(result.err, "** BUILD FAILED **\n\n");
  CHECK_NOT_CONTAINS(result.out, "CompileC");

  result = build(dir, {"-alltargets", "-sdk", "iphoneos", "ARCHS=arm64",
                       "CODE_SIGN_IDENTITY=-"});
  CHECK_EQ(result.exitCode, 65);
  CHECK_CONTAINS(result.out, "error: Ad Hoc code signing is not allowed with "
                             "SDK 'iOS ");
  CHECK_NOT_CONTAINS(result.out, "CompileC");

  result = build(dir, {"-alltargets", "-sdk", "iphoneos", "ARCHS=arm64",
                       "DEVELOPMENT_TEAM=ABCDE12345"});
  CHECK_NOT_CONTAINS(result.out, "error: Signing for");
}

TEST("manual signing with an identity needs a team") {
  // Measured with the tool project: CODE_SIGN_STYLE = Manual,
  // CODE_SIGN_IDENTITY = "Apple Development" and no team fails before the
  // first step, for iphoneos and for macOS.
  const std::string dir = harness::copyProject("tool");
  const std::string error = dir + "/tool.xcodeproj: error: Signing for "
                                  "\"tool\" requires a development team.";
  ut::RunResult result =
      build(dir, {"-alltargets", "-sdk", "iphoneos", "ARCHS=arm64",
                  "CODE_SIGN_STYLE=Manual"});
  CHECK_EQ(result.exitCode, 65);
  CHECK_CONTAINS(result.out, error);
  CHECK_NOT_CONTAINS(result.out, "CompileC");

  result = build(dir, {"-alltargets", "CODE_SIGN_STYLE=Manual",
                       "CODE_SIGN_IDENTITY=Apple Development"});
  CHECK_EQ(result.exitCode, 65);
  CHECK_CONTAINS(result.out, error);
  CHECK_NOT_CONTAINS(result.out, "CompileC");
}

TEST("independent steps run at the same time") {
  const std::string dir = harness::copyProject("tool");
  const ut::RunResult result =
      build(dir,
            {"-alltargets", "-configuration", "Debug", "ARCHS=x86_64 arm64",
             "-jobs", "2"},
            {"FAKE_SLEEP=0.3"});
  REQUIRE(result.exitCode == 0);
  std::string parallel;
  REQUIRE(ut::readFile(harness::toolLog() + ".parallel", parallel));
  CHECK_EQ(parallel, "start\nstart\nend\nend\n");
}

TEST("one job at a time with -jobs 1") {
  const std::string dir = harness::copyProject("tool");
  const ut::RunResult result =
      build(dir,
            {"-alltargets", "-configuration", "Debug", "ARCHS=x86_64 arm64",
             "-jobs", "1"},
            {"FAKE_SLEEP=0.1"});
  REQUIRE(result.exitCode == 0);
  std::string parallel;
  REQUIRE(ut::readFile(harness::toolLog() + ".parallel", parallel));
  CHECK_EQ(parallel, "start\nend\nstart\nend\n");
}

TEST("clean removes the build directory") {
  // Measured with clean-tool: -alltargets clean removes build/ as a whole.
  const std::string dir = harness::copyProject("tool");
  const std::vector<std::string> args = {"-alltargets", "-configuration",
                                         "Debug", "ARCHS=x86_64"};
  REQUIRE(build(dir, args).exitCode == 0);
  std::vector<std::string> clean = args;
  clean.push_back("clean");
  const ut::RunResult result = build(dir, clean);
  CHECK_EQ(result.exitCode, 0);
  CHECK_CONTAINS(result.out, "** CLEAN SUCCEEDED **\n\n");
  CHECK(!util::pathExists(dir + "/build"));

  // clean build: everything runs again.
  clean.push_back("build");
  const ut::RunResult again = build(dir, clean);
  CHECK_EQ(again.exitCode, 0);
  CHECK_CONTAINS(again.out, "** CLEAN SUCCEEDED **\n\n");
  CHECK_CONTAINS(getKinds(again.out), "CompileC,Ld,CodeSign");
}

TEST("clean does not remove the sources") {
  const std::string dir = harness::copyProject("tool");

  for (const std::string setting : {"SYMROOT", "OBJROOT"}) {
    const ut::RunResult result =
        build(dir, {"-alltargets", setting + "=" + dir, "clean"});
    CHECK_EQ(result.exitCode, 65);
    CHECK_CONTAINS(result.err, "unable to remove '" + dir +
                                   "': the sources of the project are in it");
    CHECK(util::pathExists(dir + "/main.c"));
  }
}

TEST("clean keeps the outputs of scripts outside of the build directories") {
  const std::string dir = harness::copyProject("multi-target");
  const std::string file = dir + "/multi-target.xcodeproj/project.pbxproj";
  const std::string output = "\"$(DERIVED_FILE_DIR)/info.txt\",";
  std::string text;
  REQUIRE(ut::readFile(file, text));
  REQUIRE(text.find(output) != std::string::npos);
  text.replace(text.find(output), output.size(), output + " App/extra.txt,");
  REQUIRE(ut::writeFile(file, text));
  const std::vector<std::string> args = {
      "-scheme", "App", "-derivedDataPath", dir + "/dd", "ARCHS=x86_64"};
  std::vector<std::string> clean = args;
  clean.push_back("clean");
  REQUIRE(build(dir, args).exitCode == 0);
  CHECK_EQ(build(dir, clean).exitCode, 0);
  CHECK(util::pathExists(dir + "/App/extra.txt"));
  // The script runs again although this output is still there.
  CHECK_CONTAINS(getKinds(build(dir, args).out), "PhaseScriptExecution");
}

TEST("clean of a scheme removes the products and intermediate files") {
  // Measured with clean-tool-scheme: the products directory and
  // XCBuildData stay.
  const std::string dir = harness::copyProject("tool");
  const std::vector<std::string> args = {
      "-scheme", "tool", "-derivedDataPath", dir + "/dd", "ARCHS=x86_64"};
  REQUIRE(build(dir, args).exitCode == 0);
  std::vector<std::string> clean = args;
  clean.push_back("clean");
  CHECK_EQ(build(dir, clean).exitCode, 0);
  CHECK(!util::pathExists(dir + "/dd/Build/Products/Debug/tool"));
  CHECK(!util::pathExists(dir + "/dd/Build/Intermediates.noindex/"
                                "tool.build/Debug/tool.build"));
  CHECK(util::isDirectory(dir + "/dd/Build/Products/Debug"));
  CHECK(util::isDirectory(dir + "/dd/Build/Intermediates.noindex/"
                                "XCBuildData"));
}

TEST("without dsymutil, there is no dSYM file") {
  const std::string dir = harness::copyProject("tool");
  const ut::RunResult result =
      build(dir, {"-alltargets", "ARCHS=x86_64"}, {"FAKE_NO_DSYMUTIL=1"});
  CHECK_EQ(result.exitCode, 0);
  CHECK_CONTAINS(result.out, "warning: xcrun cannot find dsymutil; no dSYM "
                             "file for " +
                                 dir + "/build/Release/tool.dSYM\n");
  CHECK(!util::pathExists(dir + "/build/Release/tool.dSYM"));
  CHECK(util::isDirectory(dir + "/build/Release"));
}

TEST("a missing codesign is an error with a hint") {
  const std::string dir = harness::copyProject("tool");
  const ut::RunResult result =
      build(dir, {"-alltargets", "ARCHS=x86_64"},
            {"CODESIGN=" + ut::tmpDir() + "/no-codesign"});
  CHECK_EQ(result.exitCode, 65);
  CHECK_CONTAINS(result.out, "; set CODESIGN to the codesign of OSXCross, "
                             "or CODE_SIGNING_ALLOWED=NO\n");

  const ut::RunResult withoutSigning = build(
      dir, {"-alltargets", "ARCHS=x86_64", "CODE_SIGNING_ALLOWED=NO"},
      {"CODESIGN=" + ut::tmpDir() + "/no-codesign"});
  CHECK_EQ(withoutSigning.exitCode, 0);
}

// The layout of the products of the multi-target project in Apple's
// build: the framework with its links, embedded in the app without its
// headers, and the output of the script phase.
TEST("an app with an embedded framework and a script") {
  const std::string dir = harness::copyProject("multi-target");
  const std::vector<std::string> args = {"-alltargets", "-configuration",
                                         "Debug", "ARCHS=x86_64"};
  ut::RunResult result = build(dir, args);
  CHECK_EQ(result.err, "");
  REQUIRE(result.exitCode == 0);
  const std::string products = dir + "/build/Debug";
  std::string target;
  REQUIRE(util::readLink(products + "/Core.framework/Versions/Current",
                         target));
  CHECK_EQ(target, "A");
  REQUIRE(util::readLink(products + "/Core.framework/Core", target));
  CHECK_EQ(target, "Versions/Current/Core");
  CHECK(util::isRegularFile(products +
                            "/Core.framework/Versions/A/Headers/Core.h"));

  const std::string embedded = products + "/App.app/Contents/Frameworks/"
                                          "Core.framework";
  CHECK(util::isRegularFile(embedded + "/Versions/A/Core"));
  CHECK(util::isRegularFile(embedded + "/Versions/A/Resources/Info.plist"));
  CHECK(!util::pathExists(embedded + "/Headers"));
  CHECK(!util::pathExists(embedded + "/Versions/A/Headers"));

  std::string info;
  REQUIRE(ut::readFile(products + "/App.app/Contents/Resources/info.txt",
                       info));
  CHECK_EQ(info, "built App Debug\n");
  CHECK(util::isRegularFile(products + "/App.app/Contents/Resources/"
                                       "extras/extra.txt"));
  CHECK(util::isRegularFile(products + "/App.app/Contents/PkgInfo"));
  CHECK(util::isRegularFile(products + "/libUtil.a"));

  // The script has an output, so it does not run again. As in Apple's
  // second build of multi-target, the framework is copied and signed
  // again, and so is the app.
  result = build(dir, args);
  CHECK_EQ(getKinds(result.out),
           "Copy,CodeSign,ProcessInfoPlistFile,CodeSign");
}

TEST("a script of a target with a space and parentheses in its name") {
  const std::string dir = harness::copyProject("names");
  const ut::RunResult result =
      build(dir, {"-alltargets", "-configuration", "Debug", "ARCHS=x86_64"});
  CHECK_EQ(result.err, "");
  REQUIRE(result.exitCode == 0);
  const std::string temp = dir + "/build/names.build/Debug/names (Mac).build";
  CHECK_CONTAINS(result.out, "    /bin/sh -c " + dir +
                                 "/build/names.build/Debug/names\\\\\\ "
                                 "\\\\\\(Mac\\\\\\).build/Script-");
  std::string ran;
  REQUIRE(ut::readFile(temp + "/DerivedSources/ran.txt", ran));
  CHECK_EQ(ran, "names (Mac)\n");
  CHECK(util::isRegularFile(dir + "/build/Debug/names"));
}

TEST("a target of a referenced project is built into its own folder") {
  // outer links libinner.a, the product of a target of inner.xcodeproj,
  // which outer.xcodeproj references. As in Apple's log of nested, inner
  // builds into inner/build, and outer links the library by its path.
  const std::string dir = harness::copyProject("nested");
  const ut::RunResult result =
      build(dir, {"-project", "outer.xcodeproj", "-target", "outer",
                  "-configuration", "Debug", "ARCHS=x86_64"});
  CHECK_EQ(result.err, "");
  REQUIRE(result.exitCode == 0);
  CHECK_CONTAINS(result.out, "(in target 'inner' from project 'inner')");
  CHECK(util::isRegularFile(dir + "/inner/build/Debug/libinner.a"));
  CHECK(util::isRegularFile(dir + "/build/Debug/outer"));
  CHECK(!util::pathExists(dir + "/build/Debug/libinner.a"));
  CHECK_CONTAINS(result.out, " " + dir + "/inner/build/Debug/libinner.a ");
  CHECK_NOT_CONTAINS(result.out, " -linner ");
}
