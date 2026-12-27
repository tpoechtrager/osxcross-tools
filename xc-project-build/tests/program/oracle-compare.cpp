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


// tests/scripts/oracle-compare.py with a small oracle of its own: the tool
// project, its -list output as Apple's xcodebuild writes it, and the
// -showBuildSettings output of xc-project-build with the paths of a Mac put
// in, as if Apple's xcodebuild had written it.

#include <string>

#include <sys/stat.h>

#include "common/tests/harness/python.h"
#include "harness/program.h"
#include "harness/sdk.h"
#include "harness/toolchain.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

const char *const MacProject = "/Users/macuser/oc-xcodebuild.noindex/"
                               "projects/tool";
const char *const MacSDK = "/Applications/Xcode.app/Contents/Developer/"
                           "Platforms/MacOSX.platform/Developer/SDKs/"
                           "MacOSX26.5.sdk";

void replaceAll(std::string &text, const std::string &from,
                const std::string &to) {
  if (from.empty())
    return;

  for (size_t pos = text.find(from); pos != std::string::npos;
       pos = text.find(from, pos + to.size()))
    text.replace(pos, from.size(), to);
}

// The oracle in tmpDir()/oracle. In the settings, 'from' is replaced by
// 'to' after the paths.
std::string makeOracle(const std::string &bin, const std::string &from,
                       const std::string &to) {
  const std::string oracle = ut::tmpDir() + "/oracle";
  REQUIRE(ut::makeDirs(oracle + "/projects"));
  REQUIRE(ut::runProcess({"/bin/cp", "-R", harness::projectDir("tool"),
                          oracle + "/projects/tool"},
                         {"PATH=/usr/bin:/bin"})
              .exitCode == 0);

  const std::string invocation =
      "Command line invocation:\n    /Applications/Xcode.app/Contents/"
      "Developer/usr/bin/xcodebuild";
  REQUIRE(ut::writeFile(
      oracle + "/apple/tool/list.txt",
      invocation + " -project tool.xcodeproj -list\n\n"
                   "Information about project \"tool\":\n"
                   "    Targets:\n        tool\n\n"
                   "    Build Configurations:\n        Debug\n        "
                   "Release\n\n"
                   "    If no build configuration is specified and -scheme "
                   "is not passed then \"Release\" is used.\n\n"
                   "    Schemes:\n        tool\n\n"));

  const ut::RunResult result = harness::runProgram(
      {"-project", "tool.xcodeproj", "-target", "tool", "-configuration",
       "Debug", "-showBuildSettings"},
      oracle + "/projects/tool", {"PATH=" + bin + ":/usr/bin:/bin"});
  REQUIRE(result.exitCode == 0);

  std::string settings = result.out;
  replaceAll(settings, harness::programPath(),
             "/Applications/Xcode.app/Contents/Developer/usr/bin/"
             "xcodebuild");
  replaceAll(settings, oracle + "/projects/tool", MacProject);
  replaceAll(settings, harness::fakeSDKPath("macosx"), MacSDK);
  replaceAll(settings, ut::tmpDir(), "/Users/macuser");
  replaceAll(settings, "= tester", "= macuser");
  replaceAll(settings, from, to);
  settings.insert(settings.find("    DSTROOT"),
                  "    DEVELOPER_DIR = /Applications/Xcode.app/Contents/"
                  "Developer\n");
  REQUIRE(ut::writeFile(oracle + "/apple/tool/settings/tool.Debug.txt",
                        settings));
  return oracle;
}

// Compares with the oracle; with 'haveSDK' false, xcrun finds no SDK for
// xc-project-build.
ut::RunResult compare(const std::string &from, const std::string &to,
                      bool haveSDK = true) {
  const std::string bin = harness::makeFakeSDKs();
  const std::string oracle = makeOracle(bin, from, to);
  // macOS has an xcrun in /usr/bin that would find its SDK.
  const std::string noSDK = ut::tmpDir() + "/no-sdk";
  REQUIRE(ut::writeFile(noSDK + "/xcrun", "#!/bin/sh\nexit 1\n", 0755));
  return ut::runProcess(
      {harness::requirePython(), "-I",
       ut::sourceDir() + "/tests/scripts/oracle-compare.py", "--oracle",
       oracle, "--xcodebuild", harness::linkPath(), "tool"},
      {std::string("PATH=") + (haveSDK ? bin : noSDK) + ":/usr/bin:/bin",
       "HOME=" + ut::tmpDir(), "USER=tester"});
}

} // unnamed namespace

TEST("output that matches the oracle") {
  const ut::RunResult result = compare("", "");
  CHECK_EQ(result.err, "");
  CHECK_EQ(result.exitCode, 0);
  CHECK_CONTAINS(result.out, "tool/list.txt: same\n");
  CHECK_CONTAINS(result.out, "tool/settings/tool.Debug.txt [tool]: ");
  CHECK_CONTAINS(result.out, " same, 0 different, 1 only Apple's, "
                             "0 only ours\n");
}

TEST("a setting with another value or only in our output") {
  ut::RunResult result =
      compare("GCC_OPTIMIZATION_LEVEL = 0", "GCC_OPTIMIZATION_LEVEL = s");
  CHECK_EQ(result.exitCode, 1);
  CHECK_CONTAINS(result.out, " same, 1 different, 1 only Apple's, "
                             "0 only ours\n"
                             "    GCC_OPTIMIZATION_LEVEL:\n"
                             "      apple: s\n"
                             "      ours:  0\n");

  result = compare("    YACC", "    YACC");
  CHECK_EQ(result.exitCode, 0);

  result = compare("    VALID_ARCHS = arm64 arm64e i386 x86_64\n", "");
  CHECK_EQ(result.exitCode, 1);
  CHECK_CONTAINS(result.out, " same, 0 different, 1 only Apple's, "
                             "1 only ours\n"
                             "    VALID_ARCHS: only ours: arm64 arm64e i386 "
                             "x86_64\n");
}

TEST("settings of an SDK that this host does not have are skipped") {
  // Apple's SDKROOT is a path and ours is the name "macosx", as for the
  // iPhoneOS SDK of the Mac on a host with only a macOS SDK.
  const ut::RunResult result = compare("", "", /*haveSDK=*/false);
  CHECK_CONTAINS(result.out, " skipped (SDK not installed)\n");
  CHECK(result.out.find("    SDKROOT:\n") == std::string::npos);
  CHECK(result.out.find("LLVM_TARGET_TRIPLE_OS_VERSION:\n") ==
        std::string::npos);
  CHECK(result.out.find("MACOSX_DEPLOYMENT_TARGET:\n") == std::string::npos);
}

TEST("settings of an SDK of another version are skipped") {
  // Apple's SDK is version 26.4 and ours 26.5, as for the iOS 27.3 SDK of
  // OSXCross against the iOS 26.5 SDK of the Mac.
  const ut::RunResult result = compare("26.5", "26.4");
  CHECK_EQ(result.exitCode, 0);
  CHECK_CONTAINS(result.out, " skipped (other SDK version)\n");
  CHECK(result.out.find("    SDK_NAME:\n") == std::string::npos);
  CHECK(result.out.find("    SDK_VERSION:\n") == std::string::npos);
}

namespace {

// A case of apple/_cli as measure-cli-mac.sh writes it.
void writeCLICase(const std::string &oracle, const std::string &name,
                  const std::string &command, int code,
                  const std::string &out, const std::string &err) {
  const std::string base = oracle + "/apple/_cli/" + name;
  REQUIRE(ut::writeFile(base + ".cmd", command + "\n"));
  REQUIRE(ut::writeFile(base + ".rc", std::to_string(code) + "\n"));
  REQUIRE(ut::writeFile(base + ".out", out));
  REQUIRE(ut::writeFile(base + ".err", err));
}

ut::RunResult compareCLI(const std::string &oracle, const std::string &name) {
  return ut::runProcess(
      {harness::requirePython(), "-I",
       ut::sourceDir() + "/tests/scripts/oracle-compare.py", "--oracle",
       oracle, "--xcodebuild", harness::linkPath(), "_cli/" + name},
      {"PATH=/usr/bin:/bin", "HOME=" + ut::tmpDir(), "USER=tester"});
}

const char *const MacBin = "/Applications/Xcode.app/Contents/Developer/"
                           "Toolchains/XcodeDefault.xctoolchain/usr/bin/";

// An oracle whose build.txt is the -dry-run output of xc-project-build for
// the tool project in the form of Apple's log: paths of the Mac, the tools
// of the toolchain called by their path.
struct PlanOracle {
  std::string dir;
  std::string log;
};

PlanOracle makePlanOracle(const std::string &bin) {
  PlanOracle oracle;
  oracle.dir = ut::tmpDir() + "/oracle";
  REQUIRE(ut::makeDirs(oracle.dir + "/projects"));
  REQUIRE(ut::runProcess({"/bin/cp", "-R", harness::projectDir("tool"),
                          oracle.dir + "/projects/tool"},
                         {"PATH=/usr/bin:/bin"})
              .exitCode == 0);

  const ut::RunResult result = harness::runProgram(
      {"-project", "tool.xcodeproj", "-alltargets", "-configuration",
       "Debug", "ARCHS=x86_64", "-dry-run"},
      oracle.dir + "/projects/tool", {"PATH=" + bin + ":/usr/bin:/bin"});
  REQUIRE(result.exitCode == 0);

  std::string log = result.out;
  replaceAll(log, " -dry-run\n", "\n");
  replaceAll(log, harness::programPath(),
             "/Applications/Xcode.app/Contents/Developer/usr/bin/"
             "xcodebuild");
  replaceAll(log, oracle.dir + "/projects/tool", MacProject);
  replaceAll(log, harness::fakeSDKPath("macosx"), MacSDK);
  replaceAll(log, "    xcrun ", std::string("    ") + MacBin);
  oracle.log = log;
  return oracle;
}

// Runs the comparison of the build plan of the tool project.
ut::RunResult comparePlan(const PlanOracle &oracle, const std::string &bin) {
  REQUIRE(ut::writeFile(oracle.dir + "/apple/tool/build.txt", oracle.log));
  return ut::runProcess(
      {harness::requirePython(), "-I",
       ut::sourceDir() + "/tests/scripts/oracle-compare.py", "--oracle",
       oracle.dir, "--xcodebuild", harness::linkPath(), "tool"},
      {"PATH=" + bin + ":/usr/bin:/bin", "HOME=" + ut::tmpDir(),
       "USER=tester"});
}

} // unnamed namespace

TEST("a command line case of the oracle") {
  const std::string oracle = ut::tmpDir() + "/oracle";
  REQUIRE(ut::makeDirs(oracle + "/projects"));
  REQUIRE(ut::runProcess({"/bin/cp", "-R", harness::projectDir("tool"),
                          oracle + "/projects/tool"},
                         {"PATH=/usr/bin:/bin"})
              .exitCode == 0);
  const std::string stamp =
      "2026-12-06 14:17:09.792 xcodebuild[28246:185268] Writing error "
      "result bundle to /var/folders/lf/T/ResultBundle.xcresult\n";
  const std::string message =
      "xcodebuild: error: The project 'tool.xcodeproj' does not contain a "
      "target named 'nope'.\n";
  const std::string out =
      "Command line invocation:\n    /Users/macuser/oc-xcodebuild.noindex/"
      "Xcode.app/Contents/Developer/usr/bin/xcodebuild -project "
      "tool.xcodeproj -target nope\n\n";
  const std::string command =
      "cd tool; xcodebuild -project tool.xcodeproj -target nope";
  writeCLICase(oracle, "target-nope", command, 65, out, stamp + message);

  ut::RunResult result = compareCLI(oracle, "target-nope");
  CHECK_EQ(result.exitCode, 0);
  CHECK_EQ(result.out, "_cli/target-nope: same\n");

  writeCLICase(oracle, "target-nope", command, 66, out, stamp + message);
  result = compareCLI(oracle, "target-nope");
  CHECK_EQ(result.exitCode, 1);
  CHECK_CONTAINS(result.out, "_cli/target-nope: different\n"
                             "    exit code: apple 66, ours 65\n");

  writeCLICase(oracle, "target-nope", command, 65, "",
               stamp + "xcodebuild: error: other\n");
  result = compareCLI(oracle, "target-nope");
  CHECK_EQ(result.exitCode, 1);
  CHECK_CONTAINS(result.out, "    messages:\n"
                             "      apple: ['xcodebuild: error: other']\n");
  CHECK_CONTAINS(result.out, "    stdout:\n");
}

TEST("a build plan that matches the log") {
  const std::string bin = harness::makeFakeSDKs();
  const PlanOracle oracle = makePlanOracle(bin);
  const ut::RunResult result = comparePlan(oracle, bin);
  CHECK_EQ(result.err, "");
  CHECK_EQ(result.exitCode, 0);
  CHECK_CONTAINS(result.out, "tool/build.txt: ");
  CHECK_CONTAINS(result.out, " steps same, 0 different or missing\n");
}

TEST("steps and arguments that are skipped on purpose") {
  const std::string bin = harness::makeFakeSDKs();
  PlanOracle oracle = makePlanOracle(bin);
  const std::string target = " (in target 'tool' from project 'tool')";
  // A step of the explicit module build, and Xcode's SDK stat cache.
  oracle.log += "\nScanDependencies /x/main.o /x/main.c normal x86_64 c "
                "com.apple.compilers.llvm.clang.1_0.compiler" +
                target + "\n    cd /x\n    scan\n\n";
  replaceAll(oracle.log, " -x c ",
             " -x c -ivfsstatcache /var/cache/x.sdkstatcache ");
  // A global step is not compared.
  oracle.log += "\nCreateBuildDirectory /x/y\n    cd /x\n    mkdir\n\n";
  const ut::RunResult result = comparePlan(oracle, bin);
  CHECK_EQ(result.exitCode, 0);
  CHECK_CONTAINS(result.out, " steps same, 0 different or missing\n");
}

TEST("a response file is expanded") {
  const std::string bin = harness::makeFakeSDKs();
  PlanOracle oracle = makePlanOracle(bin);
  const size_t start = oracle.log.find(" -std\\=gnu11 ");
  REQUIRE(start != std::string::npos);
  const size_t end = oracle.log.find(" -MMD ", start);
  REQUIRE(end != std::string::npos);
  const std::string flags = oracle.log.substr(start + 1, end - start - 1);
  const std::string resp = "/Users/macuser/dd/abc-common-args.resp";
  oracle.log.replace(start + 1, end - start - 1, "@" + resp);
  oracle.log += "\nWriteAuxiliaryFile " + resp +
                " (in target 'tool' from project 'tool')\n    cd " +
                MacProject + "\n    write-file " + resp + "\n" + flags +
                "\n\n";
  const ut::RunResult result = comparePlan(oracle, bin);
  CHECK_EQ(result.exitCode, 0);
  CHECK_CONTAINS(result.out, " steps same, 0 different or missing\n");
}

TEST("a different argument and a missing step") {
  const std::string bin = harness::makeFakeSDKs();
  PlanOracle oracle = makePlanOracle(bin);
  replaceAll(oracle.log, " -O0 ", " -O3 ");
  oracle.log += "\nCpResource /x/y.txt /x/z.txt (in target 'tool' from "
                "project 'tool')\n    cd " +
                std::string(MacProject) + "\n    builtin-copy /x/z.txt\n\n";
  const ut::RunResult result = comparePlan(oracle, bin);
  CHECK_EQ(result.exitCode, 1);
  CHECK_CONTAINS(result.out, "      replace: apple -O3 | ours -O0\n");
  CHECK_CONTAINS(result.out, "    only Apple's: CpResource /x/y.txt "
                             "/x/z.txt [tool]\n");
}

TEST("steps in another order than in Apple's log") {
  const std::string bin = harness::makeFakeSDKs();
  PlanOracle oracle = makePlanOracle(bin);
  // The link step in front of the compile step.
  const size_t compile = oracle.log.find("\nCompileC ");
  const size_t link = oracle.log.find("\nLd ");
  REQUIRE(compile != std::string::npos);
  REQUIRE(link != std::string::npos);
  REQUIRE(compile < link);
  const size_t linkEnd = oracle.log.find("\n\n", link + 1) + 1;
  const std::string linkStep = oracle.log.substr(link, linkEnd - link);
  oracle.log.erase(link, linkEnd - link);
  oracle.log.insert(compile, linkStep);
  const ut::RunResult result = comparePlan(oracle, bin);
  CHECK_EQ(result.exitCode, 1);
  CHECK_CONTAINS(result.out, "    order in Apple's log: tool: CompileC ");
}

TEST("command line cases in the directory of another project") {
  const std::string oracle = ut::tmpDir() + "/oracle";
  REQUIRE(ut::makeDirs(oracle + "/projects"));
  REQUIRE(ut::runProcess({"/bin/cp", "-R", harness::projectDir("dylib"),
                          oracle + "/projects/dylib"},
                         {"PATH=/usr/bin:/bin"})
              .exitCode == 0);
  const std::string out =
      "Command line invocation:\n    /Users/macuser/oc-xcodebuild.noindex/"
      "Xcode.app/Contents/Developer/usr/bin/xcodebuild -target nope\n\n";
  const std::string err = "xcodebuild: error: The project 'dylib.xcodeproj' "
                          "does not contain a target named 'nope'.\n";
  writeCLICase(oracle, "in-dylib", "cd dylib; xcodebuild -target nope", 65,
               out, err);
  writeCLICase(oracle, "in-nowhere", "cd nowhere; xcodebuild -target nope",
               65, out, err);

  ut::RunResult result = compareCLI(oracle, "in-dylib");
  CHECK_EQ(result.exitCode, 0);
  CHECK_EQ(result.out, "_cli/in-dylib: same\n");
  result = compareCLI(oracle, "in-nowhere");
  CHECK_EQ(result.exitCode, 0);
  CHECK_EQ(result.out, "_cli/in-nowhere: skipped (no directory nowhere)\n");
}

// --build with the fake tools: the oracle has the logs of a build and a
// second build and a tree with the product and one file that this build
// does not make.
TEST("a build is compared with Apple's tree") {
  const std::string bin = harness::makeFakeToolchain();
  const std::string oracle = ut::tmpDir() + "/oracle";
  REQUIRE(ut::makeDirs(oracle + "/projects"));
  REQUIRE(ut::runProcess({"/bin/cp", "-R", harness::projectDir("tool"),
                          oracle + "/projects/tool"},
                         {"PATH=/usr/bin:/bin"})
              .exitCode == 0);
  const std::string dd = "/Users/macuser/oc-xcodebuild.noindex/dd/tool";
  const std::string log =
      "Command line invocation:\n    /Applications/Xcode.app/Contents/"
      "Developer/usr/bin/xcodebuild -project tool.xcodeproj -alltargets "
      "-configuration Debug SYMROOT=" +
      dd + "/Build/Products OBJROOT=" + dd +
      "/Build/Intermediates.noindex ARCHS=x86_64 -verbose build\n\n"
      "CompileC " +
      dd + "/main.o " + MacProject +
      "/main.c normal x86_64 c com.apple.compilers.llvm.clang.1_0.compiler "
      "(in target 'tool' from project 'tool')\n    cd " +
      MacProject + "\n    clang\n\n** BUILD SUCCEEDED **\n\nexit=0\n";
  REQUIRE(ut::writeFile(oracle + "/apple/tool/build.txt", log));
  REQUIRE(ut::writeFile(oracle + "/apple/tool/build-second.txt", log));
  REQUIRE(ut::writeFile(
      oracle + "/apple/tool/tree.txt",
      // The fake linker writes the product without the mode of a program.
      "Regular File|7|-rw-r--r--|./Build/Products/Debug/tool|\n"
      "Regular File|1|-rw-r--r--|./Build/Products/Debug/extra.txt|\n"
      "Directory|96|drwxr-xr-x|./Build/Products/Debug|\n"
      "Directory|96|drwxr-xr-x|./Build/Products|\n"
      "Directory|96|drwxr-xr-x|./Build|\n"
      "Directory|96|drwxr-xr-x|.|\n"));

  const ut::RunResult result = ut::runProcess(
      {harness::requirePython(), "-I",
       ut::sourceDir() + "/tests/scripts/oracle-compare.py", "--oracle",
       oracle, "--xcodebuild", harness::linkPath(), "--no-plan",
       "--build", "tool"},
      {"PATH=" + bin + ":/usr/bin:/bin", "HOME=" + ut::tmpDir(),
       "USER=tester", "TMPDIR=" + ut::tmpDir()});
  CHECK_EQ(result.err, "");
  CHECK_EQ(result.exitCode, 1);
  CHECK_CONTAINS(result.out, "    touch main.c: CompileC,Ld,CodeSign\n");
  CHECK_CONTAINS(result.out, "\n    only Apple's: Regular File "
                             "./Build/Products/Debug/extra.txt\n");
  CHECK_CONTAINS(result.out, "\n    only ours: Directory "
                             "./Build/Intermediates.noindex\n");
  // The product itself is the same file with the same mode.
  CHECK_NOT_CONTAINS(result.out, "Products/Debug/tool:");
  CHECK_NOT_CONTAINS(result.out, "second build ran");
}

// The logs can come from Macs of different users, and no file outside of the
// copy of the project is touched.
TEST("--build touches only a source of the copy") {
  const std::string bin = harness::makeFakeToolchain();
  const std::string oracle = ut::tmpDir() + "/oracle";
  REQUIRE(ut::makeDirs(oracle + "/projects"));
  REQUIRE(ut::runProcess({"/bin/cp", "-R", harness::projectDir("tool"),
                          oracle + "/projects/tool"},
                         {"PATH=/usr/bin:/bin"})
              .exitCode == 0);
  const std::string outside = ut::tmpDir() + "/outside.c";
  REQUIRE(ut::writeFile(outside, ""));
  struct stat before;
  REQUIRE(stat(outside.c_str(), &before) == 0);
  const std::string log =
      "Command line invocation:\n    xcodebuild -project tool.xcodeproj "
      "build\n\nCompileC main.o " +
      outside +
      " normal x86_64 c com.apple.compilers.llvm.clang.1_0.compiler (in "
      "target 'tool' from project 'tool')\n    clang\n\n** BUILD SUCCEEDED "
      "**\n\nexit=0\n";
  REQUIRE(ut::writeFile(oracle + "/apple/tool/build.txt", log));
  REQUIRE(ut::writeFile(oracle + "/apple/tool/tree.txt",
                        "Directory|96|drwxr-xr-x|.|\n"));
  const ut::RunResult result = ut::runProcess(
      {harness::requirePython(), "-I",
       ut::sourceDir() + "/tests/scripts/oracle-compare.py", "--oracle",
       oracle, "--xcodebuild", harness::linkPath(), "--no-plan", "--build",
       "tool"},
      {"PATH=" + bin + ":/usr/bin:/bin", "HOME=" + ut::tmpDir(),
       "USER=tester", "TMPDIR=" + ut::tmpDir()});
  CHECK_NOT_CONTAINS(result.out, "touch outside.c");
  struct stat after;
  REQUIRE(stat(outside.c_str(), &after) == 0);
  CHECK_EQ(after.st_mtime, before.st_mtime);
}
