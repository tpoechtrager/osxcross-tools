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

#include <cstdint>
#include <unistd.h>
#include <string>
#include <vector>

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

const uint32_t ArmType = 0x0100000c;
const uint32_t IntelType = 0x01000007;

// A universal file with a slice for each CPU type, enough to be read as one.
std::string universalFile(const std::vector<uint32_t> &cpuTypes) {
  std::string data;
  const auto add = [&data](uint32_t value) {
    for (int shift = 24; shift >= 0; shift -= 8)
      data += static_cast<char>(value >> shift);
  };
  add(0xcafebabe);
  add(static_cast<uint32_t>(cpuTypes.size()));

  for (size_t i = 0; i < cpuTypes.size(); ++i) {
    add(cpuTypes[i]);
    add(cpuTypes[i] == 0x01000007 ? 3 : 0);
    add(static_cast<uint32_t>(4096 * (i + 1)));
    add(16);
    add(12);
  }

  data.resize(4096 * cpuTypes.size() + 16);
  return data;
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
                            universalFile({ArmType, IntelType}), 0755));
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

// A compiler of the project: writes "<directory>|<SDKROOT>|<arguments>" to
// <dir>/<name>.log, runs 'first' and then the clang of the toolchain.
std::string makeCompiler(const std::string &dir, const std::string &bin,
                         const std::string &name,
                         const std::string &first = std::string()) {
  const std::string path = dir + "/" + name;
  REQUIRE(ut::writeFile(path,
                        "#!/bin/sh\necho \"$PWD|$SDKROOT|$*\" >> '" + path +
                            ".log'\n" + first + "exec '" + bin +
                            "/xcrun' clang \"$@\"\n",
                        0755));
  return path;
}

std::string readLog(const std::string &compiler) {
  std::string log;
  ut::readFile(compiler + ".log", log);
  return log;
}

// The command lines of the links in text.
std::vector<std::string> getLinks(const std::string &text) {
  std::vector<std::string> links;

  for (const std::string &line : ut::splitLines(text)) {
    if (line.find(" -filelist ") != std::string::npos)
      links.push_back(line);
  }

  return links;
}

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

TEST("sanitizers: -dry-run and clean ask no compiler of the project") {
  Extensions project;
  const std::string linker = makeCompiler(project.dir, project.bin, "cc");
  const std::vector<std::string> arguments = {
      "-enableAddressSanitizer", "YES", "LD=" + linker};

  std::vector<std::string> dryRun = arguments;
  dryRun.push_back("-dry-run");
  const ut::RunResult result = project.build(dryRun, /*libraries=*/false);
  CHECK_EQ(result.exitCode, 0);
  CHECK_CONTAINS(result.out, "libclang_rt.asan_osx_dynamic.dylib");
  CHECK_CONTAINS(result.out, "-no_warn_duplicate_libraries");

  std::vector<std::string> clean = arguments;
  clean.push_back("clean");
  CHECK_EQ(project.build(clean, /*libraries=*/false).exitCode, 0);
  CHECK(!ut::pathExists(linker + ".log"));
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

// The directory, the environment and -B of the link.
TEST("sanitizers: the linker is asked as the link runs it") {
  const std::string dir = harness::copyProject("tool");
  const std::string bin = harness::makeFakeToolchain();
  const std::string compiler = makeCompiler(
      dir, bin, "cc",
      "case \"$*\" in\n"
      "*'-B /old '*-Wl,-reproducible*)\n"
      "  echo 'ld: unknown option: -reproducible' >&2; exit 1 ;;\n"
      "esac\n");
  const size_t slash = dir.rfind('/');
  const ut::RunResult result = harness::runProgram(
      {"-project", dir.substr(slash + 1) + "/tool.xcodeproj", "-target",
       "tool", "LD=./cc", "OTHER_LDFLAGS=-B /old"},
      dir.substr(0, slash), {"PATH=" + bin + ":/usr/bin:/bin"});
  CHECK_EQ(result.exitCode, 0);

  const std::string log = readLog(compiler);
  CHECK_CONTAINS(log, "-Wl,-reproducible");

  for (const std::string &line : ut::splitLines(log)) {
    CHECK_CONTAINS(line, dir + "|" + harness::fakeSDKPath("macosx") + "|");
  }

  const std::vector<std::string> links = getLinks(log);
  REQUIRE(!links.empty());

  for (const std::string &link : links)
    CHECK_NOT_CONTAINS(link, "-reproducible");
}

TEST("sanitizers: a linker that cannot be asked fails the build") {
  const std::string dir = harness::copyProject("tool");
  const std::string bin = harness::makeFakeToolchain();
  REQUIRE(ut::writeFile(dir + "/cc", "#!/nonexistent/sh\n", 0755));
  const ut::RunResult result = harness::runProgram(
      {"-project", "tool.xcodeproj", "-target", "tool", "LD=./cc"}, dir,
      {"PATH=" + bin + ":/usr/bin:/bin"});
  CHECK_EQ(result.exitCode, 65);
  CHECK_CONTAINS(result.out,
                 "cannot ask the linker which options it takes");
}

TEST("sanitizers: a setting of one architecture") {
  Extensions project;
  const std::string config = ut::tmpDir() + "/arm64.xcconfig";
  REQUIRE(ut::writeFile(config, "ENABLE_ADDRESS_SANITIZER[arch=arm64] = YES\n",
                        0644));
  CHECK_EQ(project.build({"-xcconfig", config, "ARCHS=arm64 x86_64"}).exitCode,
           0);
  CHECK(project.exists(
      "Host.app/Contents/Frameworks/libclang_rt.asan_osx_dynamic.dylib"));
  int rpaths = 0;

  for (const std::string &link : getLinks(harness::readToolLog("clang"))) {
    if (link.find("-rpath") != std::string::npos) {
      CHECK_CONTAINS(link, "-target arm64-");
      ++rpaths;
    }
  }

  CHECK_EQ(rpaths, 1);
}

TEST("sanitizers: compilers of the architectures with different libraries") {
  const std::string name = "/lib/darwin/libclang_rt.asan_osx_dynamic.dylib";

  for (const bool universal : {true, false}) {
    Extensions project;
    const std::string other = ut::tmpDir() + "/other";
    REQUIRE(ut::writeFile(project.resources + name, universalFile({ArmType}),
                          0755));
    REQUIRE(ut::writeFile(
        other + name,
        universalFile(universal ? std::vector<uint32_t>{ArmType, IntelType}
                                : std::vector<uint32_t>{IntelType}),
        0755));
    const std::string linker = makeCompiler(
        project.dir, project.bin, "cc",
        "case \"$*\" in *-print-resource-dir*) echo '" + other +
            "'; exit 0 ;; esac\n");
    const std::string config = ut::tmpDir() + "/ld.xcconfig";
    REQUIRE(ut::writeFile(config, "LD[arch=x86_64] = " + linker + "\n", 0644));
    const ut::RunResult result =
        project.build({"-xcconfig", config, "ARCHS=arm64 x86_64",
                       "-enableAddressSanitizer", "YES"});

    if (universal) {
      CHECK_EQ(result.exitCode, 0);
      std::string copied;
      REQUIRE(ut::readFile(project.dir +
                               "/build/Release/Host.app/Contents/Frameworks/"
                               "libclang_rt.asan_osx_dynamic.dylib",
                           copied));
      CHECK_EQ(copied.size(), 4096u * 2 + 16);
    } else {
      CHECK_EQ(result.exitCode, 65);
      CHECK_CONTAINS(result.out, "for all of arm64 x86_64");
    }
  }
}

// As the link: LDPLUSPLUS only for an architecture with C++.
TEST("sanitizers: the library is that of the linker of each architecture") {
  const std::string dir = harness::copyProject("app");
  const std::string bin = harness::makeFakeToolchain();
  const std::string file = dir + "/app.xcodeproj/project.pbxproj";
  std::string project;
  REQUIRE(ut::readFile(file, project));
  const std::string c = "sourcecode.c.objc;\n\t\t\tpath = main.m;";
  const size_t pos = project.find(c);
  REQUIRE(pos != std::string::npos);
  project.replace(pos, c.size(),
                  "sourcecode.cpp.objcpp;\n\t\t\tpath = main.mm;");

  REQUIRE(ut::writeFile(file, project));
  std::string source;
  REQUIRE(ut::readFile(dir + "/main.m", source));
  REQUIRE(ut::writeFile(dir + "/main.mm", source));
  const std::string cc = makeCompiler(dir, bin, "cc");
  const std::string cxx = makeCompiler(dir, bin, "cxx");
  REQUIRE(ut::writeFile(
      dir + "/resources/lib/darwin/libclang_rt.asan_osx_dynamic.dylib",
      universalFile({ArmType, IntelType}), 0755));
  REQUIRE(ut::writeFile(dir + "/arm64.xcconfig",
                        "EXCLUDED_SOURCE_FILE_NAMES[arch=arm64] = main.mm\n",
                        0644));
  const ut::RunResult result = harness::runProgram(
      {"-project", "app.xcodeproj", "-target", "app", "-xcconfig",
       "arm64.xcconfig", "ARCHS=arm64 x86_64", "-enableAddressSanitizer",
       "YES", "LD=" + cc, "LDPLUSPLUS=" + cxx},
      dir,
      {"PATH=" + bin + ":/usr/bin:/bin",
       "FAKE_RESOURCES=" + dir + "/resources"});
  CHECK_EQ(result.exitCode, 0);
  CHECK_CONTAINS(readLog(cc), "-target arm64-");
  CHECK_CONTAINS(readLog(cxx), "-target x86_64-");
  CHECK_NOT_CONTAINS(readLog(cxx), "-target arm64-");
}

TEST("sanitizers: no library for the stable ABI of the system") {
  Extensions project;
  CHECK_EQ(project
               .build({"-enableAddressSanitizer", "YES",
                       "ENABLE_SYSTEM_SANITIZERS=YES"},
                      /*libraries=*/false)
               .exitCode,
           0);
  CHECK(!project.exists("Host.app/Contents/Frameworks"));
  // Xcode 27.3 adds the rpath all the same.
  CHECK_CONTAINS(harness::readToolLog("clang"),
                 "-rpath -Xlinker @executable_path/../Frameworks ");
}

TEST("sanitizers: -resource-dir of the link") {
  Extensions project;
  const std::string other = ut::tmpDir() + "/other";
  const std::string name = "/lib/darwin/libclang_rt.asan_osx_dynamic.dylib";
  REQUIRE(ut::writeFile(other + name,
                        universalFile({ArmType, IntelType}) + "other", 0755));
  const std::string linker = makeCompiler(
      project.dir, project.bin, "cc",
      "case \"$*\" in *'-resource-dir " + other +
          " '*-print-resource-dir*) echo '" + other + "'; exit 0 ;; esac\n");
  CHECK_EQ(project
               .build({"-enableAddressSanitizer", "YES", "LD=" + linker,
                       "OTHER_LDFLAGS=-resource-dir " + other})
               .exitCode,
           0);
  std::string copied;
  REQUIRE(ut::readFile(project.dir +
                           "/build/Release/Host.app/Contents/Frameworks/"
                           "libclang_rt.asan_osx_dynamic.dylib",
                       copied));
  CHECK_CONTAINS(copied, "other");
}

TEST("sanitizers: -Xarch_ is only for its architecture") {
  const std::string dir = harness::copyProject("tool");
  const std::string bin = harness::makeFakeToolchain();
  const std::string compiler = makeCompiler(
      dir, bin, "cc",
      "case \"$*\" in\n"
      "*-B/old*-Wl,-reproducible*)\n"
      "  echo 'ld: unknown option: -reproducible' >&2; exit 1 ;;\n"
      "esac\n");
  const ut::RunResult result = harness::runProgram(
      {"-project", "tool.xcodeproj", "-target", "tool", "ARCHS=arm64 x86_64",
       "LD=./cc", "OTHER_LDFLAGS=-Xarch_x86_64 -B/old"},
      dir, {"PATH=" + bin + ":/usr/bin:/bin"});
  CHECK_EQ(result.exitCode, 0);
  const std::vector<std::string> links = getLinks(readLog(compiler));
  CHECK_EQ(links.size(), 2u);

  for (const std::string &link : links) {
    CHECK_EQ(link.find("-reproducible") == std::string::npos,
             link.find("-target x86_64-") != std::string::npos);
  }
}

// Each compiler needs a library, and the one that is copied all
// architectures.
TEST("sanitizers: a library that does not serve all architectures") {
  const std::string name = "/lib/darwin/libclang_rt.asan_osx_dynamic.dylib";

  for (const bool missing : {false, true}) {
    Extensions project;
    const std::string none = ut::tmpDir() + "/none";
    std::string first;

    // Both compilers have the same thin library, or one of them has none.
    if (missing) {
      first = "case \"$*\" in *-print-resource-dir*) echo '" + none +
              "'; exit 0 ;; esac\n";
    } else {
      REQUIRE(ut::writeFile(project.resources + name,
                            universalFile({ArmType}), 0755));
    }

    const std::string linker =
        makeCompiler(project.dir, project.bin, "cc", first);
    const std::string config = ut::tmpDir() + "/ld.xcconfig";
    REQUIRE(ut::writeFile(config, "LD[arch=x86_64] = " + linker + "\n", 0644));
    const ut::RunResult result =
        project.build({"-xcconfig", config, "ARCHS=arm64 x86_64",
                       "-enableAddressSanitizer", "YES"});
    CHECK_EQ(result.exitCode, 65);
    CHECK_CONTAINS(result.out,
                   missing ? "which the sanitizer needs"
                           : "for all of arm64 x86_64");
  }
}

TEST("sanitizers: a compiler that cannot be asked for its resources") {
  Extensions project;
  // Gone after the first question, so that the second cannot start.
  const std::string linker = makeCompiler(
      project.dir, project.bin, "cc",
      "case \"$*\" in *-print-file-name=*) rm \"$0\"; echo x; exit 0 ;; "
      "esac\n");
  const ut::RunResult result =
      project.build({"-enableAddressSanitizer", "YES", "LD=" + linker});
  CHECK_EQ(result.exitCode, 65);
  CHECK_CONTAINS(result.out, "cannot ask the compiler for libclang_rt.asan");
}
