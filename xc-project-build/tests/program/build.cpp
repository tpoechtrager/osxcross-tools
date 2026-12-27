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

#include <csignal>
#include <ctime>
#include <string>
#include <vector>

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include "common/base/platform/lock.h"
#include "common/base/platform/platform.h"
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

// A copy of the names project whose script phase runs the text with sh. The
// path of the program is in $PROGRAM.
std::string copyProjectWithScript(const std::string &text) {
  const std::string dir = harness::copyProject("names");
  const std::string file = dir + "/names.xcodeproj/project.pbxproj";
  const std::string script =
      "echo \\\"$TARGET_NAME\\\" > \\\"$SCRIPT_OUTPUT_FILE_0\\\"";
  std::string project;
  REQUIRE(ut::readFile(file, project));
  REQUIRE(project.find(script) != std::string::npos);
  project.replace(project.find(script), script.size(),
                  "exec sh \\\"$SRCROOT/phase.sh\\\"");
  REQUIRE(ut::writeFile(file, project));
  REQUIRE(ut::writeFile(dir + "/phase.sh",
                        "PROGRAM='" + harness::programPath() + "'\n" + text));
  return dir;
}

void replaceInFile(const std::string &file, const std::string &from,
                   const std::string &to) {
  std::string text;
  REQUIRE(ut::readFile(file, text));
  REQUIRE(text.find(from) != std::string::npos);
  text.replace(text.find(from), from.size(), to);
  REQUIRE(ut::writeFile(file, text));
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
               "--timestamp=none --generate-entitlement-der "
               "--strip-disallowed-xattrs " +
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

TEST("paths lose . and .. as in Xcode, without following links") {
  const std::string dir = harness::copyProject("tool");
  REQUIRE(mkdir((dir + "/x").c_str(), 0777) == 0);
  REQUIRE(mkdir((dir + "/x/y").c_str(), 0777) == 0);
  REQUIRE(symlink("x/y", (dir + "/link").c_str()) == 0);
  const std::string file = dir + "/tool.xcodeproj/project.pbxproj";
  std::string project;
  REQUIRE(ut::readFile(file, project));
  const size_t at = project.find("path = main.c;");
  REQUIRE(at != std::string::npos);
  project.replace(at, 14, "path = \"link/../main.c\";");
  ut::writeFile(file, project);

  // Apple's xcodebuild compiles main.c next to the project, not the one in
  // x, where the link leads.
  const ut::RunResult result = build(
      dir, {"-project", "x/../tool.xcodeproj", "-target", "tool",
            "-configuration", "Debug", "ARCHS=x86_64", "-dry-run",
            "SYMROOT=" + dir + "/x/../out"});
  REQUIRE(result.exitCode == 0);
  CHECK_CONTAINS(result.out, " -c " + dir + "/main.c ");
  CHECK_CONTAINS(result.out, "\n    cd " + dir + "\n");
  CHECK_CONTAINS(result.out, "-o " + dir + "/out/Debug/tool\n");
}

TEST("Optional libraries and frameworks are linked weakly") {
  // The arguments of Apple's xcodebuild 27.3 for files of a Frameworks
  // phase with "Optional" (the attribute Weak).
  const std::string dir = harness::copyProject("tool");
  const std::string file = dir + "/tool.xcodeproj/project.pbxproj";
  std::string project;
  REQUIRE(ut::readFile(file, project));
  const char *const names[] = {
      "System/Library/Frameworks/Foundation.framework", "usr/lib/libz.tbd",
      "usr/lib/plain.tbd"};
  std::string objects, files;

  for (int i = 0; i < 3; ++i) {
    const std::string n = std::to_string(i);
    objects += "R" + n + " = { isa = PBXFileReference; path = " + names[i] +
               "; sourceTree = SDKROOT; };\n" + "B" + n +
               " = { isa = PBXBuildFile; fileRef = R" + n +
               "; settings = { ATTRIBUTES = (Weak, ); }; };\n";
    files += "B" + n + ",";
  }

  const std::string phase = "isa = PBXFrameworksBuildPhase;";
  size_t at = project.find("files = (", project.find(phase));
  REQUIRE(at != std::string::npos);
  project.insert(at + 9, files);
  at = project.find("objects = {");
  REQUIRE(at != std::string::npos);
  project.insert(at + 11, "\n" + objects);
  ut::writeFile(file, project);

  const ut::RunResult result = build(dir, {"-alltargets", "-configuration",
                                           "Debug", "ARCHS=x86_64",
                                           "-dry-run"});
  REQUIRE(result.exitCode == 0);
  CHECK_CONTAINS(result.out, " -weak_framework Foundation -weak-lz "
                             "-weak_library ");
  CHECK_CONTAINS(result.out, "/usr/lib/plain.tbd ");
}

TEST("a framework of another project is linked by the path of its binary") {
  // As Apple's xcodebuild 27.3 does.
  const std::string dir = harness::copyProject("nested");
  const auto replace = [](const std::string &file, const std::string &from,
                          const std::string &to) {
    std::string text;
    REQUIRE(ut::readFile(file, text));
    size_t at = text.find(from);
    REQUIRE(at != std::string::npos);

    for (; at != std::string::npos; at = text.find(from, at + to.size()))
      text.replace(at, from.size(), to);

    ut::writeFile(file, text);
  };
  const std::string inner = dir + "/inner/inner.xcodeproj/project.pbxproj";
  replace(inner, "product-type.library.static", "product-type.framework");
  replace(inner, "libinner.a", "inner.framework");
  replace(dir + "/outer.xcodeproj/project.pbxproj", "libinner.a",
          "inner.framework");

  const ut::RunResult result =
      build(dir, {"-target", "outer", "-configuration", "Debug",
                  "ARCHS=x86_64", "-dry-run"});
  REQUIRE(result.exitCode == 0);
  CHECK_CONTAINS(result.out, "/inner.framework/Versions/A/inner -");
  CHECK_NOT_CONTAINS(result.out, " -framework inner ");
}

TEST("equal products of two projects are linked by their own paths") {
  // other is a copy of inner, so the file names and the ids of the targets
  // are the same.
  const std::string dir = harness::copyProject("nested");
  REQUIRE(util::copyTree(dir + "/inner", dir + "/other", {}));
  const std::string file = dir + "/outer.xcodeproj/project.pbxproj";
  std::string text;
  REQUIRE(ut::readFile(file, text));
  const auto add = [&text](const std::string &before,
                           const std::string &added) {
    const size_t at = text.find(before);
    REQUIRE(at != std::string::npos);
    text.insert(at, added);
  };
  add("/* End PBXBuildFile section */",
      "0A00000000000000000000A2 = { isa = PBXBuildFile;"
      " fileRef = 0A00000000000000000000B3; };\n");
  add("/* End PBXContainerItemProxy section */",
      "0A00000000000000000000C0 = { isa = PBXContainerItemProxy;"
      " containerPortal = 0A00000000000000000000B1; proxyType = 1;"
      " remoteGlobalIDString = 21BBE2B80E1C3DE6974102FF;"
      " remoteInfo = inner; };\n"
      "0A00000000000000000000C1 = { isa = PBXContainerItemProxy;"
      " containerPortal = 0A00000000000000000000B1; proxyType = 2;"
      " remoteGlobalIDString = 792A0FD97BF2F330231A518C;"
      " remoteInfo = inner; };\n");
  add("/* End PBXFileReference section */",
      "0A00000000000000000000B1 = { isa = PBXFileReference;"
      " lastKnownFileType = \"wrapper.pb-project\";"
      " path = other/inner.xcodeproj; sourceTree = \"<group>\"; };\n");
  add("/* End PBXGroup section */",
      "0A00000000000000000000D2 = { isa = PBXGroup;"
      " children = (0A00000000000000000000B3); name = Products;"
      " sourceTree = \"<group>\"; };\n");
  add("/* End PBXReferenceProxy section */",
      "0A00000000000000000000B3 = { isa = PBXReferenceProxy;"
      " fileType = archive.ar; path = libinner.a;"
      " remoteRef = 0A00000000000000000000C1;"
      " sourceTree = BUILT_PRODUCTS_DIR; };\n");
  add("/* End PBXTargetDependency section */",
      "0A00000000000000000000E0 = { isa = PBXTargetDependency; name = inner;"
      " targetProxy = 0A00000000000000000000C0; };\n");
  // The entries of the lists.
  add("0A0000000000000000000002,", "0A00000000000000000000A2, ");
  add("0A0000000000000000000060,", "0A00000000000000000000E0, ");
  add("0A0000000000000000000011,\n", "0A00000000000000000000B1, ");
  add("{\n\t\t\t\t\tProductGroup",
      "{ ProductGroup = 0A00000000000000000000D2;"
      " ProjectRef = 0A00000000000000000000B1; }, ");
  REQUIRE(ut::writeFile(file, text));

  const ut::RunResult result =
      build(dir, {"-project", "outer.xcodeproj", "-target", "outer",
                  "-configuration", "Debug", "ARCHS=x86_64"});
  CHECK_EQ(result.err, "");
  REQUIRE(result.exitCode == 0);
  const size_t link = result.out.find("\nLd " + dir + "/build/Debug/outer ");
  REQUIRE(link != std::string::npos);
  const std::string command = result.out.substr(link);
  CHECK_CONTAINS(command, " " + dir + "/inner/build/Debug/libinner.a ");
  CHECK_CONTAINS(command, " " + dir + "/other/build/Debug/libinner.a ");
}

// Measured with Xcode 27.3: CC=clang keeps the order and uses no response
// file, CC=<path to clang> does not.
TEST("a compiler set by its name alone keeps the order of the arguments") {
  const std::string dir = harness::copyProject("tool");
  const std::string bin = harness::makeFakeToolchain();
  const std::vector<std::string> env = {"PATH=" + bin + ":/usr/bin:/bin"};
  const auto compile = [&](const std::string &compiler) {
    const ut::RunResult result = harness::runProgram(
        {"-project", "tool.xcodeproj", "-target", "tool", "-dry-run",
         "CC=" + compiler},
        dir, env);
    CHECK_EQ(result.exitCode, 0);
    const size_t x = result.out.find(" -x c ");
    REQUIRE(x != std::string::npos);
    return result.out.substr(x, result.out.find('\n', x) - x);
  };

  // The dependency options come after those that were sorted.
  const std::string byName = compile("clang");
  const std::string byPath = compile(bin + "/clang");
  CHECK_NE(byName, byPath);
  CHECK_CONTAINS(byName, " -x c -target ");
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

TEST("the compiler of an iOS build is that of its SDK") {
  const std::string dir = harness::copyProject("tool");
  const ut::RunResult result =
      build(dir, {"-alltargets", "-sdk", "iphoneos", "ARCHS=arm64",
                  "CODE_SIGNING_ALLOWED=NO"});
  CHECK_EQ(result.err, "");
  CHECK_EQ(result.exitCode, 0);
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

TEST("a universal product is made again after a build for one architecture") {
  for (const char *name : {"tool", "static-lib"}) {
    ut::Context context(name);
    const std::string dir = harness::copyProject(name);
    const std::vector<std::string> universal = {"-alltargets",
                                                "ARCHS=arm64 x86_64"};
    REQUIRE(build(dir, universal).exitCode == 0);
    CHECK_EQ(getKinds(build(dir, universal).out), "");

    // Writes the same file with Ld or Libtool.
    REQUIRE(build(dir, {"-alltargets", "ARCHS=arm64"}).exitCode == 0);
    CHECK_CONTAINS(getKinds(build(dir, universal).out),
                   "CreateUniversalBinary");
  }
}

TEST("code that cannot be compiled stops the build") {
  struct Case {
    const char *type;
    const char *name;
  };

  for (const Case &row : {Case{"sourcecode.metal", "shader.metal"},
                          Case{"sourcecode.mig", "server.defs"}}) {
    ut::Context context(row.type);
    REQUIRE(util::removeTree(ut::tmpDir() + "/app"));
    const std::string dir = harness::copyProject("app");
    const std::string file = dir + "/app.xcodeproj/project.pbxproj";
    replaceInFile(file,
                  "lastKnownFileType = sourcecode.c.objc;\n\t\t\t"
                  "path = AppDelegate.m;",
                  "lastKnownFileType = " + std::string(row.type) +
                      ";\n\t\t\tpath = " + row.name + ";");
    const ut::RunResult result = build(dir, {"-alltargets", "ARCHS=x86_64"});
    CHECK_EQ(result.exitCode, 65);
    CHECK_CONTAINS(result.out, "error: cannot compile " + dir + "/" +
                                   row.name + " of type " + row.type +
                                   " (in target 'app' from project 'app')\n");
    CHECK_CONTAINS(result.err, "** BUILD FAILED **");
    // Nothing was built.
    CHECK_NOT_CONTAINS(result.out, "CompileC");
    CHECK(!util::pathExists(dir + "/build"));
    CHECK_EQ(build(dir, {"-alltargets", "clean"}).exitCode, 0);

    // The dry run shows the errors in the place of steps.
    const ut::RunResult dry = build(dir, {"-alltargets", "-dry-run"});
    CHECK_EQ(dry.exitCode, 0);
    CHECK_CONTAINS(dry.out, "    error: cannot compile " + dir + "/" +
                                row.name + " of type " + row.type + "\n");
  }
}

// A copy of the tool project whose target has a build rule with these
// settings.
std::string copyProjectWithRule(const std::string &settings) {
  REQUIRE(util::removeTree(ut::tmpDir() + "/tool"));
  const std::string dir = harness::copyProject("tool");
  const std::string file = dir + "/tool.xcodeproj/project.pbxproj";
  replaceInFile(file, "/* Begin PBXFileReference section */\n",
                "/* Begin PBXFileReference section */\n"
                "\t\tBBBB00000000000000000001 = {isa = PBXBuildRule; " +
                    settings + " };\n");
  replaceInFile(file, "buildRules = (\n",
                "buildRules = (\nBBBB00000000000000000001,\n");
  return dir;
}

TEST("a build rule for a source stops the build") {
  struct Case {
    const char *settings;
    const char *rule; // as the message names it
  };

  for (const Case &row :
       {Case{"compilerSpec = com.apple.compilers.gcc; "
             "fileType = sourcecode.c.c;",
             "the build rule for 'sourcecode.c.c'"},
        Case{"compilerSpec = com.apple.compilers.gcc; "
             "fileType = pattern.proxy; filePatterns = \"*.x */ma?n.c\";",
             "the build rule for '*.x */ma?n.c'"},
        Case{"compilerSpec = com.apple.compilers.gcc; name = Old; "
             "fileType = sourcecode.c;",
             "the build rule 'Old'"}}) {
    ut::Context context(row.rule);
    const std::string dir = copyProjectWithRule(row.settings);
    const ut::RunResult result = build(dir, {"-alltargets", "ARCHS=x86_64"});
    CHECK_EQ(result.exitCode, 65);
    CHECK_CONTAINS(result.out,
                   "error: cannot compile " + dir +
                       "/main.c of type sourcecode.c.c: " + row.rule +
                       " is not supported (in target 'tool' from project "
                       "'tool')\n");
    CHECK_NOT_CONTAINS(result.out, "CompileC");
  }
}

TEST("a build rule that changes nothing") {
  for (const std::string settings :
       {"compilerSpec = com.apple.compilers.proxy.script; "
        "fileType = pattern.proxy; filePatterns = \"*.proto */no/main.c\";",
        "compilerSpec = com.apple.compilers.proxy.script; "
        "fileType = sourcecode.c.objc;",
        "compilerSpec = com.apple.compilers.llvm.clang.1_0; "
        "fileType = sourcecode.c.c;"}) {
    ut::Context context(settings);
    const std::string dir = copyProjectWithRule(settings);
    const ut::RunResult result = build(dir, {"-alltargets", "ARCHS=x86_64"});
    CHECK_EQ(result.exitCode, 0);
    CHECK_CONTAINS(result.out, "CompileC");
  }
}

TEST("a file that needs a tool of Xcode gets a warning") {
  const std::string dir = harness::copyProject("app");
  const std::string file = dir + "/app.xcodeproj/project.pbxproj";
  replaceInFile(file, "lastKnownFileType = text;\n\t\t\tpath = data.txt;",
                "lastKnownFileType = folder.assetcatalog;\n\t\t\t"
                "path = Assets.xcassets;");
  REQUIRE(ut::writeFile(dir + "/Assets.xcassets/Contents.json", "{}"));
  const ut::RunResult result = build(dir, {"-alltargets"});
  CHECK_EQ(result.exitCode, 0);
  const std::string warning =
      "warning: " + dir + "/Assets.xcassets: folder.assetcatalog is not "
      "compiled, it is copied as it is (in target 'app' from project 'app')\n";
  REQUIRE(result.out.find(warning) != std::string::npos);
  // Once, not for each architecture.
  CHECK_EQ(result.out.find(warning), result.out.rfind(warning));
}

TEST("-quiet prints only warnings and errors") {
  const std::string dir = harness::copyProject("tool");
  const std::vector<std::string> args = {"-alltargets", "-quiet",
                                         "ARCHS=x86_64"};
  ut::RunResult result = build(dir, args);
  CHECK_EQ(result.exitCode, 0);
  CHECK_EQ(result.out, "");
  CHECK_EQ(result.err, "");
  CHECK(util::isRegularFile(dir + "/build/Release/tool"));

  result = build(dir, {"-alltargets", "-quiet", "clean"});
  CHECK_EQ(result.exitCode, 0);
  CHECK_EQ(result.out, "");

  // The output of a script is that of a command, as with Xcode.
  const std::string names =
      copyProjectWithScript("echo from-script\nexit 1\n");
  result = build(names, args);
  CHECK_EQ(result.exitCode, 65);
  CHECK_CONTAINS(result.out, "from-script\n");
  CHECK_NOT_CONTAINS(result.out, "PhaseScriptExecution");
  CHECK_EQ(result.err, "** BUILD FAILED **\n\n");
}

// As Xcode 27.3 passes these to the compiler and the linker.
TEST("a path setting stays one item of a list") {
  const std::string dir = ut::tmpDir() + "/dir with space";
  REQUIRE(platform::renameFile(harness::copyProject("tool"), dir));
  REQUIRE(ut::writeFile(
      dir + "/t.xcconfig",
      "MYDIR = $(SRCROOT)/var\n"
      "HEADER_SEARCH_PATHS = $(SRCROOT)/un \"$(PROJECT_DIR)/qu\" "
      "$(PROJECT_DIR)/a b $(MYDIR)\n"
      "LIBRARY_SEARCH_PATHS = $(SRCROOT)/lib\n"
      "OTHER_CFLAGS = -DA=$(SRCROOT) -I\"$(SRCROOT)/oc\"\n"
      "GCC_PREPROCESSOR_DEFINITIONS = B=\\\"$(SYMROOT)\\\"\n"));
  const ut::RunResult result =
      build(dir, {"-alltargets", "ARCHS=x86_64", "-xcconfig", "t.xcconfig",
                  "SYMROOT=" + dir + "/sym dir", "-dry-run"});
  REQUIRE(result.exitCode == 0);
  std::string root;

  for (char c : dir)
    root += c == ' ' ? std::string("\\ ") : std::string(1, c);

  for (const std::string &argument :
       {"-I" + root + "/un ", "-I" + root + "/qu ", "-I" + root + "/a -Ib ",
        "-I" + root + "/var ", "-L" + root + "/lib ",
        "-L" + root + "/sym\\ dir/Release ", "-DA\\=" + root + " ",
        "-I" + root + "/oc ",
        "-DB\\=\\\"" + root + "/sym\\ dir\\\" "}) {
    ut::Context context(argument);
    CHECK_CONTAINS(result.out, argument);
  }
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

TEST("clean does not remove the sources in a marked directory") {
  const std::string dir = harness::copyProject("tool");
  const std::string out = ut::tmpDir() + "/out";
  REQUIRE(build(dir, {"-alltargets", "ARCHS=x86_64", "SYMROOT=" + out})
              .exitCode == 0);
  REQUIRE(platform::renameFile(dir, out + "/moved"));
  const ut::RunResult result =
      build(out + "/moved", {"-alltargets", "SYMROOT=" + out, "clean"});
  CHECK_EQ(result.exitCode, 65);
  CHECK_CONTAINS(result.err, "the sources of the project are in it");
  CHECK(util::pathExists(out + "/moved/main.c"));
}

TEST("relative build directories start at the project directory") {
  const std::string dir = harness::copyProject("tool");
  const std::string other = ut::tmpDir() + "/elsewhere";
  REQUIRE(ut::writeFile(other + "/keep", ""));
  std::vector<std::string> args = {
      "-project",     dir + "/tool.xcodeproj",
      "-alltargets",  "ARCHS=x86_64",
      "SYMROOT=sym",  "OBJROOT=./obj/../obj",
      "CONFIGURATION_BUILD_DIR=products"};
  const ut::RunResult result = build(other, args);
  CHECK_EQ(result.err, "");
  REQUIRE(result.exitCode == 0);
  CHECK(util::isRegularFile(dir + "/products/tool"));
  CHECK(util::isRegularFile(dir + "/obj/XCBuildData/"
                                  "osxcross-build-state.txt"));
  CHECK(!util::pathExists(other + "/sym"));
  CHECK(!util::pathExists(other + "/obj"));
  CHECK(!util::pathExists(other + "/products"));

  args.push_back("clean");
  platform::DirectoryLock lock;
  REQUIRE(lock.lock(dir + "/obj"));
  CHECK_CONTAINS(build(other, args).err,
                 "the build directory '" + dir + "/obj' is locked");
  lock.unlock();

  CHECK_EQ(build(other, args).exitCode, 0);
  CHECK(!util::pathExists(dir + "/products"));
  CHECK(!util::pathExists(dir + "/obj"));
  CHECK(!util::pathExists(dir + "/sym"));
}

TEST("a dollar sign in the path of the project is not a reference") {
  for (const std::string name : {"$NAME", "$(NAME)", "${NAME}", "a$$b"}) {
    ut::Context context(name);
    const std::string dir = ut::tmpDir() + "/" + name;
    REQUIRE(platform::renameFile(harness::copyProject("tool"), dir));
    const ut::RunResult result = build(dir, {"-alltargets", "ARCHS=x86_64"});
    CHECK_EQ(result.err, "");
    CHECK_EQ(result.exitCode, 0);
    CHECK(util::isRegularFile(dir + "/build/Release/tool"));
    CHECK_EQ(build(dir, {"-alltargets", "clean"}).exitCode, 0);
    CHECK(!util::pathExists(dir + "/build"));
  }
}

// Xcode 27.3 refuses these directories, too, with exit code 65. It removes
// SYMROOT before it looks at OBJROOT, though.
TEST("clean keeps a directory that no build created") {
  const std::string dir = harness::copyProject("tool");
  const std::string foreign = ut::tmpDir() + "/foreign";
  const std::string created = ut::tmpDir() + "/created";
  const std::string link = ut::tmpDir() + "/link";
  REQUIRE(ut::writeFile(foreign + "/keep", ""));
  REQUIRE(build(dir, {"-alltargets", "ARCHS=x86_64", "SYMROOT=" + created})
              .exitCode == 0);
  REQUIRE(ut::makeDirs(created + "/sub"));
  REQUIRE(ut::makeSymlink(created, link));

  // The directory that the message names, and the settings.
  const std::vector<std::vector<std::string>> cases = {
      {foreign, "SYMROOT=" + foreign},
      {foreign, "SYMROOT=" + created, "OBJROOT=" + foreign},
      {foreign, "SYMROOT=" + created, "CONFIGURATION_BUILD_DIR=" + foreign},
      {created + "/sub", "SYMROOT=" + created, "OBJROOT=" + created + "/sub"},
      {link, "SYMROOT=" + link},
  };

  for (const std::vector<std::string> &row : cases) {
    ut::Context context(row.back());
    std::vector<std::string> args = {"-alltargets", "ARCHS=x86_64"};
    args.insert(args.end(), row.begin() + 1, row.end());

    // A build in the directory does not change that.
    REQUIRE(build(dir, args).exitCode == 0);
    args.push_back("clean");
    args.push_back("build");
    const ut::RunResult result = build(dir, args);
    CHECK_EQ(result.exitCode, 65);
    CHECK_CONTAINS(result.err,
                   "xcodebuild: error: unable to remove '" + row[0] +
                       "': xc-project-build did not create this directory.");
    CHECK_CONTAINS(result.out, "** CLEAN FAILED **");
    CHECK_NOT_CONTAINS(result.out, "** BUILD");
    CHECK(util::pathExists(foreign + "/keep"));
    CHECK(util::pathExists(created + "/Release/tool"));
  }

  // The rest of the marked directory goes with it.
  CHECK_EQ(build(dir, {"-alltargets", "SYMROOT=" + created, "clean"}).exitCode,
           0);
  CHECK(!util::pathExists(created));
}

TEST("clean keeps an empty directory that was there before the build") {
  const std::string dir = harness::copyProject("tool");
  REQUIRE(ut::makeDirs(dir + "/build"));
  REQUIRE(build(dir, {"-alltargets", "ARCHS=x86_64"}).exitCode == 0);
  CHECK_EQ(build(dir, {"-alltargets", "clean"}).exitCode, 65);
  CHECK(util::pathExists(dir + "/build/Release/tool"));
}

TEST("a build directory that is a link to nothing is an error") {
  // Without the check, the build never ends.
  for (const std::string setting : {"SYMROOT", "OBJROOT"}) {
    ut::Context context(setting);
    const std::string dir = harness::copyProject("tool");
    const std::string link = dir + "/link";
    const std::string gone = ut::tmpDir() + "/gone";
    REQUIRE(util::removeTree(link));
    REQUIRE(ut::makeSymlink(gone, link));
    const ut::RunResult result =
        build(dir, {"-alltargets", "ARCHS=x86_64", setting + "=" + link});
    CHECK_EQ(result.exitCode, 65);
    CHECK_CONTAINS(result.err, "unable to create '" + link +
                                   "': it is a symbolic link to '" + gone +
                                   "', which does not exist");
    CHECK(!util::pathExists(gone));
  }
}

TEST("a clean that failed can be repeated") {
  if (geteuid() == 0)
    SKIP("root may remove everything");

  const std::string dir = harness::copyProject("tool");
  REQUIRE(build(dir, {"-alltargets", "ARCHS=x86_64"}).exitCode == 0);
  REQUIRE(ut::writeFile(dir + "/build/zz/file", ""));
  REQUIRE(util::setMode(dir + "/build/zz", 0555));
  const ut::RunResult result = build(dir, {"-alltargets", "clean"});
  CHECK_EQ(result.exitCode, 65);
  CHECK_CONTAINS(result.err, "Permission denied");
  REQUIRE(util::setMode(dir + "/build/zz", 0755));
  CHECK_EQ(build(dir, {"-alltargets", "clean"}).exitCode, 0);
  CHECK(!util::pathExists(dir + "/build"));
}

TEST("clean without a build directory") {
  const std::string dir = harness::copyProject("tool");
  const ut::RunResult result = build(dir, {"-alltargets", "clean"});
  CHECK_EQ(result.exitCode, 0);
  CHECK_CONTAINS(result.out, "** CLEAN SUCCEEDED **");
  CHECK(!util::pathExists(dir + "/build"));
}

TEST("clean removes the directory of the products") {
  // As Xcode 27.3, if the build created it.
  const std::string dir = harness::copyProject("tool");
  const std::string products = ut::tmpDir() + "/products";
  std::vector<std::string> args = {
      "-alltargets", "ARCHS=x86_64", "CONFIGURATION_BUILD_DIR=" + products};
  REQUIRE(build(dir, args).exitCode == 0);
  CHECK(util::pathExists(products + "/tool"));
  args.push_back("clean");
  CHECK_EQ(build(dir, args).exitCode, 0);
  CHECK(!util::pathExists(products));
  CHECK(!util::pathExists(dir + "/build"));
}

TEST("clean keeps TARGET_TEMP_DIR outside of the build directories") {
  // Xcode 27.3 leaves everything in it and succeeds.
  const std::string dir = harness::copyProject("tool");
  const std::string temp = ut::tmpDir() + "/temp";
  const std::vector<std::vector<std::string>> cases = {
      {"-alltargets"}, {"-scheme", "tool", "-derivedDataPath", dir + "/dd"}};
  REQUIRE(ut::writeFile(temp + "/keep", ""));

  for (const std::vector<std::string> &row : cases) {
    ut::Context context(row[0]);
    std::vector<std::string> args = row;
    args.push_back("ARCHS=x86_64");
    args.push_back("TARGET_TEMP_DIR=" + temp);
    REQUIRE(build(dir, args).exitCode == 0);
    args.push_back("clean");
    CHECK_EQ(build(dir, args).exitCode, 0);
    CHECK(util::pathExists(temp + "/keep"));
    // The objects are still there, but the next build makes them again.
    args.pop_back();
    CHECK_CONTAINS(getKinds(build(dir, args).out), "CompileC,Ld,");
  }
}

// Xcode 27.3 waits five seconds for its database and fails with "database is
// locked" then. It lets a clean delete the directory of a running build.
TEST("another build has OBJROOT locked") {
  const std::string dir = harness::copyProject("tool");
  const std::vector<std::string> args = {"-alltargets", "ARCHS=x86_64"};
  const std::string error = "xcodebuild: error: the build directory '" + dir +
                            "/build' is locked: another build or clean is "
                            "running in it\n";
  REQUIRE(build(dir, args).exitCode == 0);
  touchLater(dir + "/main.c");
  platform::DirectoryLock lock;
  REQUIRE(lock.lock(dir + "/build"));

  ut::RunResult result = build(dir, args);
  CHECK_EQ(result.exitCode, 65);
  CHECK_EQ(result.err, error + "** BUILD FAILED **\n\n");
  CHECK_EQ(getKinds(result.out), "");

  std::vector<std::string> other = args;
  other.push_back("clean");
  result = build(dir, other);
  CHECK_EQ(result.exitCode, 65);
  CHECK_EQ(result.err, error);
  CHECK_CONTAINS(result.out, "** CLEAN FAILED **");
  CHECK(util::pathExists(dir + "/build/Release/tool"));

  // These only read.
  for (const std::string option :
       {"-list", "-showBuildSettings", "-dry-run"}) {
    ut::Context context(option);
    CHECK_EQ(build(dir, {option}).exitCode, 0);
  }

  other.back() = "OBJROOT=" + dir + "/other";
  CHECK_EQ(build(dir, other).exitCode, 0);

  lock.unlock();
  CHECK_CONTAINS(getKinds(build(dir, args).out), "CompileC,Ld");
}

TEST("a script phase that builds the same project") {
  // As with Xcode, it needs another OBJROOT.
  const std::string dir = copyProjectWithScript(
      "[ -z \"$NESTED\" ] || exit 0\n"
      "NESTED=1; export NESTED\n"
      "for dir in build other; do\n"
      "  \"$PROGRAM\" -alltargets OBJROOT=\"$SRCROOT/$dir\" build "
      "> $dir.log 2>&1\n"
      "  echo $? > $dir.status\n"
      "done\n");
  REQUIRE(build(dir, {"-alltargets", "ARCHS=x86_64"}).exitCode == 0);
  std::string text;
  REQUIRE(ut::readFile(dir + "/build.status", text));
  CHECK_EQ(text, "65\n");
  REQUIRE(ut::readFile(dir + "/build.log", text));
  CHECK_CONTAINS(text, "the build directory '" + dir + "/build' is locked");
  REQUIRE(ut::readFile(dir + "/other.status", text));
  CHECK_EQ(text, "0\n");
}

TEST("a program that a script leaves behind does not keep the lock") {
  const std::string dir = copyProjectWithScript(
      "sleep 60 > /dev/null 2>&1 &\necho $! > pid\n");
  const std::vector<std::string> args = {"-alltargets", "ARCHS=x86_64"};
  CHECK_EQ(build(dir, args).exitCode, 0);
  CHECK_EQ(build(dir, args).exitCode, 0);
  std::string pid;
  REQUIRE(ut::readFile(dir + "/pid", pid));
  CHECK_EQ(kill(std::stoi(pid), SIGKILL), 0);
}

TEST("clean of a scheme with an odd TARGET_TEMP_DIR") {
  const std::string dir = harness::copyProject("tool");
  const std::string build = dir + "/dd/Build";
  const std::string sub = build + "/Products/sub";
  REQUIRE(ut::writeFile(build + "/keep", ""));
  REQUIRE(ut::writeFile(sub + "/keep", ""));

  // An empty one is not the current directory.
  for (const std::string &temp :
       {std::string(), std::string("."), std::string(".."),
        build + "/Products/..", build + "/Products/."}) {
    ut::Context context(temp);
    const ut::RunResult result = harness::runProgram(
        {"-project", dir + "/tool.xcodeproj", "-scheme", "tool",
         "-derivedDataPath", dir + "/dd", "TARGET_TEMP_DIR=" + temp, "clean"},
        sub, {"PATH=" + harness::makeFakeToolchain() + ":/usr/bin:/bin"});
    CHECK_EQ(result.exitCode, 0);
    CHECK(util::pathExists(build + "/keep"));
    CHECK(util::pathExists(sub + "/keep"));
  }
}

TEST("clean of a scheme with a directory that no build created") {
  // Xcode 27.3 refuses it unless it is in DerivedData; there, too, only
  // what a build created is removed.
  const std::string dir = harness::copyProject("tool");
  const std::string foreign = ut::tmpDir() + "/foreign";
  std::vector<std::string> args = {"-derivedDataPath", dir + "/dd",
                                   "-scheme",          "tool",
                                   "ARCHS=x86_64",     "SYMROOT=" + foreign};
  REQUIRE(ut::writeFile(foreign + "/keep", ""));
  REQUIRE(build(dir, args).exitCode == 0);
  args.push_back("clean");
  ut::RunResult result = build(dir, args);
  CHECK_EQ(result.exitCode, 65);
  CHECK_CONTAINS(result.err, "unable to remove '" + foreign + "'");
  CHECK(util::pathExists(foreign + "/Debug/tool"));
  CHECK(util::pathExists(foreign + "/keep"));

  args[1] = ut::tmpDir();
  result = build(dir, args);
  CHECK_EQ(result.exitCode, 65);
  CHECK(util::pathExists(foreign + "/Debug/tool"));
  CHECK(util::pathExists(foreign + "/keep"));
}

TEST("clean of a scheme keeps a folder named like a product") {
  const std::string dir = harness::copyProject("tool");
  REQUIRE(ut::writeFile(dir + "/tool/src.c", "precious"));

  // The project directory counts as a build directory here.
  const ut::RunResult result =
      build(dir, {"-scheme", "tool", "-derivedDataPath", ".",
                  "CONFIGURATION_BUILD_DIR=" + dir, "clean"});
  CHECK_EQ(result.exitCode, 0);
  CHECK(util::pathExists(dir + "/tool/src.c"));

  // A file in its place is not removed either.
  REQUIRE(util::removeTree(dir + "/tool"));
  REQUIRE(ut::writeFile(dir + "/tool", "precious"));
  CHECK_EQ(build(dir, {"-scheme", "tool", "-derivedDataPath", ".",
                       "CONFIGURATION_BUILD_DIR=" + dir, "clean"})
               .exitCode,
           65);
  CHECK(util::pathExists(dir + "/tool"));

  // Also in a directory that a build created.
  const std::string products = ut::tmpDir() + "/products";
  std::vector<std::string> args = {
      "-scheme",        "tool",        "-derivedDataPath",
      dir + "/dd",      "ARCHS=x86_64", "CONFIGURATION_BUILD_DIR=" + products};
  REQUIRE(build(dir, args).exitCode == 0);
  REQUIRE(util::removeTree(products + "/tool"));
  REQUIRE(ut::writeFile(products + "/tool/src.c", "precious"));
  args.push_back("clean");
  CHECK_EQ(build(dir, args).exitCode, 0);
  CHECK(util::pathExists(products + "/tool/src.c"));
}

// The file is found from SRCROOT, also if xc-project-build runs elsewhere.
TEST("clean keeps a file of a source tree with a relative value") {
  const std::string dir = harness::copyProject("tool");
  const std::string file = dir + "/tool.xcodeproj/project.pbxproj";
  const std::string marker = "/* Begin PBXFileReference section */\n";
  replaceInFile(file, marker,
                marker + "\t\tAAAA00000000000000000001 = {isa = "
                         "PBXFileReference; name = data; path = data; "
                         "sourceTree = VENDOR_ROOT; };\n");
  std::vector<std::string> args = {
      "-project", dir + "/tool.xcodeproj", "-alltargets", "ARCHS=x86_64",
      "VENDOR_ROOT=vendor", "CONFIGURATION_BUILD_DIR=" + dir + "/vendor"};
  REQUIRE(build(ut::tmpDir(), args).exitCode == 0);
  REQUIRE(ut::writeFile(dir + "/vendor/data", "precious"));
  args.push_back("clean");
  const ut::RunResult result = build(ut::tmpDir(), args);
  CHECK_EQ(result.exitCode, 65);
  CHECK_CONTAINS(result.err, "the sources of the project are in it");
  CHECK(util::pathExists(dir + "/vendor/data"));
}

TEST("clean keeps a directory with a file that the project lists") {
  const std::string dir = harness::copyProject("tool");
  const std::string out = ut::tmpDir() + "/out";
  const std::string file = dir + "/tool.xcodeproj/project.pbxproj";
  const std::string marker = "/* Begin PBXFileReference section */\n";
  const std::vector<std::vector<std::string>> cases = {
      {"-alltargets"},
      {"-scheme", "tool", "-derivedDataPath", dir + "/dd"}};
  std::string text;
  REQUIRE(ut::readFile(file, text));
  REQUIRE(text.find(marker) != std::string::npos);
  text.insert(text.find(marker) + marker.size(),
              "\t\tAAAA00000000000000000001 = {isa = PBXFileReference; "
              "name = data; path = \"" +
                  out +
                  "/Release/tool.dSYM/data\"; sourceTree = \"<absolute>\"; "
                  "};\n");
  REQUIRE(ut::writeFile(file, text));

  for (const std::vector<std::string> &row : cases) {
    ut::Context context(row[0]);
    std::vector<std::string> args = row;
    args.push_back("ARCHS=x86_64");
    args.push_back("-configuration");
    args.push_back("Release");
    args.push_back("SYMROOT=" + out);
    args.push_back("CONFIGURATION_BUILD_DIR=" + out + "/Release");
    REQUIRE(build(dir, args).exitCode == 0);
    REQUIRE(ut::writeFile(out + "/Release/tool.dSYM/data", "precious"));
    args.push_back("clean");
    const ut::RunResult result = build(dir, args);
    CHECK_EQ(result.exitCode, 65);
    CHECK_CONTAINS(result.err, "the sources of the project are in it");
    CHECK(util::pathExists(out + "/Release/tool.dSYM/data"));
    CHECK(util::pathExists(out + "/Release/tool"));
  }
}

// The input of the script is in SYMROOT, and no step builds into SYMROOT.
TEST("clean takes SYMROOT for a build directory") {
  const std::string dir =
      copyProjectWithScript("mkdir -p \"$BUILD_DIR/gen\"\n"
                            "echo >\"$BUILD_DIR/gen/x\"\n");
  const std::string file = dir + "/names.xcodeproj/project.pbxproj";
  const std::string out = ut::tmpDir() + "/out";
  const std::string inputs = "inputPaths = (\n";
  const std::string marker = "/* Begin PBXFileReference section */\n";
  std::string text;
  REQUIRE(ut::readFile(file, text));
  REQUIRE(text.find(inputs) != std::string::npos);
  text.insert(text.find(inputs) + inputs.size(),
              "\t\t\t\t\"$(BUILD_DIR)/gen/x\",\n");
  REQUIRE(ut::writeFile(file, text));
  const std::vector<std::string> args = {
      "-alltargets", "ARCHS=x86_64", "SYMROOT=" + out,
      "OBJROOT=" + ut::tmpDir() + "/objs",
      "CONFIGURATION_BUILD_DIR=" + ut::tmpDir() + "/products"};
  std::vector<std::string> clean = args;
  clean.push_back("clean");
  REQUIRE(build(dir, args).exitCode == 0);
  REQUIRE(util::isRegularFile(out + "/gen/x"));
  CHECK_EQ(build(dir, clean).err, "");
  CHECK(!util::pathExists(out));

  // A file that the project lists stays.
  REQUIRE(text.find(marker) != std::string::npos);
  text.insert(text.find(marker) + marker.size(),
              "\t\tAAAA00000000000000000001 = {isa = PBXFileReference; "
              "name = x; path = \"" +
                  out + "/gen/x\"; sourceTree = \"<absolute>\"; };\n");
  REQUIRE(ut::writeFile(file, text));
  REQUIRE(build(dir, args).exitCode == 0);
  const ut::RunResult result = build(dir, clean);
  CHECK_EQ(result.exitCode, 65);
  CHECK_CONTAINS(result.err, "the sources of the project are in it");
  CHECK(util::isRegularFile(out + "/gen/x"));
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

// The copy-frameworks command of Carthage reads its paths from the lists like
// this. The steps that run again are those of Xcode 27.3.
TEST("a script that copies the files of its lists") {
  const std::string dir = copyProjectWithScript(
      "exec 3< \"$SCRIPT_INPUT_FILE_LIST_0\"\n"
      "exec 4< \"$SCRIPT_OUTPUT_FILE_LIST_0\"\n"
      "while read -r from <&3 && read -r to <&4; do\n"
      "  cp \"$from\" \"$to\" || exit 1\n"
      "done\n");
  const std::string file = dir + "/names.xcodeproj/project.pbxproj";
  const std::string outputs = "\"$(DERIVED_FILE_DIR)/ran.txt\",\n\t\t\t);";
  const std::string copied = dir + "/build/Release/Frameworks/two";
  std::string text;
  REQUIRE(ut::readFile(file, text));
  REQUIRE(text.find(outputs) != std::string::npos);
  text.replace(text.find(outputs), outputs.size(),
               ");\n"
               "inputFileListPaths = (\"$(SRCROOT)/in.xcfilelist\");\n"
               "outputFileListPaths = (out.xcfilelist);");
  REQUIRE(ut::writeFile(file, text));
  REQUIRE(ut::writeFile(dir + "/in.xcfilelist",
                        "# Frameworks\n$(SRCROOT)/Carthage/one\n"
                        "Carthage/two\n"));
  REQUIRE(ut::writeFile(dir + "/out.xcfilelist",
                        "$(BUILT_PRODUCTS_DIR)/Frameworks/one\n"
                        "$(BUILT_PRODUCTS_DIR)/Frameworks/two\n"));
  REQUIRE(ut::writeFile(dir + "/Carthage/one", "1"));
  REQUIRE(ut::writeFile(dir + "/Carthage/two", "2"));
  const std::vector<std::string> args = {"-alltargets", "ARCHS=x86_64"};

  ut::RunResult result = build(dir, args);
  CHECK_EQ(result.err, "");
  REQUIRE(result.exitCode == 0);
  REQUIRE(ut::readFile(copied, text));
  CHECK_EQ(text, "2");
  CHECK_EQ(getKinds(build(dir, args).out), "");

  touchLater(dir + "/Carthage/two");
  CHECK_CONTAINS(getKinds(build(dir, args).out), "PhaseScriptExecution");
  touchLater(dir + "/in.xcfilelist");
  CHECK_CONTAINS(getKinds(build(dir, args).out), "PhaseScriptExecution");
  REQUIRE(util::removeTree(copied));
  CHECK_CONTAINS(getKinds(build(dir, args).out), "PhaseScriptExecution");
  CHECK(util::pathExists(copied));
  CHECK_EQ(getKinds(build(dir, args).out), "");

  // A missing list stops the build, but not a clean.
  REQUIRE(util::removeTree(dir + "/in.xcfilelist"));
  result = build(dir, args);
  CHECK_EQ(result.exitCode, 65);
  CHECK_CONTAINS(result.out,
                 "error: Unable to load contents of file list: '" + dir +
                     "/in.xcfilelist' (in target 'names (Mac)' from project "
                     "'names')\n");
  CHECK_EQ(result.err, "** BUILD FAILED **\n\n");
  CHECK_NOT_CONTAINS(result.out, "PhaseScriptExecution");
  CHECK_EQ(build(dir, {"-alltargets", "clean"}).exitCode, 0);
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

// Measured with Xcode 27.3.
TEST("a bundle without architectures is processed and touched, not linked") {
  const std::string dir = harness::copyProject("app");
  const std::string bin = harness::makeFakeToolchain();
  const std::vector<std::string> env = {"PATH=" + bin + ":/usr/bin:/bin"};
  const ut::RunResult result = harness::runProgram(
      {"-project", "app.xcodeproj", "-target", "app", "-dry-run",
       "EXCLUDED_ARCHS=arm64 x86_64"},
      dir, env);
  CHECK_EQ(result.exitCode, 0);
  CHECK_CONTAINS(result.out, "ProcessProductPackaging ");
  CHECK_CONTAINS(result.out, "Touch ");
  CHECK_NOT_CONTAINS(result.out, "Ld ");
  CHECK_NOT_CONTAINS(result.out, "CodeSign ");
}
