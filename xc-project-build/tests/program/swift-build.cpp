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


// Builds of targets with Swift sources, with the fake swiftc of
// harness/swift.h. In the project swift, run (a tool) imports Kit (a
// framework), which imports Lib (a static library) and Dep, a static library
// of a project with its own build directory. A build rule of Lib generates
// a Swift source and a header. The tools objcuse and vendored have
// Objective-C sources; they link Lib and a library of the source tree.

#include <algorithm>
#include <ctime>
#include <cstdint>
#include <string>
#include <vector>

#include <fcntl.h>
#include <pwd.h>
#include <sys/stat.h>
#include <unistd.h>

#include "common/base/util/file.h"
#include "harness/program.h"
#include "harness/sdk.h"
#include "harness/toolchain.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

typedef std::vector<std::string> Args;

ut::RunResult run(const std::string &dir, const Args &args,
                  const Args &env = {}) {
  const std::string bin = ut::tmpDir() + "/bin";

  // A new swiftc would make its steps run again.
  if (!util::pathExists(bin))
    REQUIRE(harness::makeFakeToolchain() == bin);

  // Installed files get the owner USER, and only the user itself can be that.
  const struct passwd *user = getpwuid(getuid());
  REQUIRE(user);
  Args environment = {"PATH=" + bin + ":/usr/bin:/bin",
                      std::string("USER=") + user->pw_name};
  environment.insert(environment.end(), env.begin(), env.end());
  return harness::runProgram(args, dir, environment);
}

// Builds a target and what it depends on.
ut::RunResult build(const std::string &dir, const std::string &target,
                    const Args &more = {}, const Args &env = {}) {
  Args args = {"-target", target};
  args.insert(args.end(), more.begin(), more.end());
  return run(dir, args, env);
}

const Args DebugArm64 = {"-configuration", "Debug", "ARCHS=arm64"};

// The runs of swiftc, as "<target> <architecture>;".
std::string getCompiled(const std::string &log) {
  const std::string kind = "SwiftDriver\\ Compilation ";
  std::string compiled;

  for (size_t i = log.find(kind); i != std::string::npos;
       i = log.find(kind, i)) {
    i += kind.size();
    const size_t space = log.find(' ', i);
    const size_t arch = log.find(" normal ", i) + 8;
    compiled += log.substr(i, space - i) + " " +
                log.substr(arch, log.find(' ', arch) - arch) + ";";
  }

  return compiled;
}

bool hasSteps(const std::string &log) {
  return log.find(" (in target '") != std::string::npos;
}

void edit(const std::string &file, const std::string &from,
          const std::string &to) {
  std::string text;
  REQUIRE(ut::readFile(file, text));
  REQUIRE(text.find(from) != std::string::npos);
  text.replace(text.find(from), from.size(), to);
  REQUIRE(ut::writeFile(file, text));
}

// Sets the modification time of a file, in seconds from now.
void setTime(const std::string &path, int seconds) {
  struct timespec times[2];
  times[0].tv_sec = times[1].tv_sec = time(nullptr) + seconds;
  times[0].tv_nsec = times[1].tv_nsec = 0;
  REQUIRE(utimensat(AT_FDCWD, path.c_str(), times, 0) == 0);
}

std::string getContent(const std::string &path) {
  std::string text;
  REQUIRE(ut::readFile(path, text));
  return text;
}

} // unnamed namespace

TEST("Swift targets are built, and not built again") {
  REQUIRE(util::removeTree(harness::toolLog()));
  const std::string dir = harness::copyProject("swift");

  for (const char *configuration : {"Debug", "Release"}) {
    ut::Context context(configuration);
    const ut::RunResult result =
        build(dir, "run", {"-configuration", configuration});
    CHECK_CONTAINS(harness::readToolLog("swiftc"),
                   " -Xfrontend -enable-cross-import-overlays ");
    CHECK_EQ(result.err, "");
    REQUIRE(result.exitCode == 0);

    for (const char *step :
         {"Dep arm64;", "Dep x86_64;", "Lib arm64;", "Lib x86_64;",
          "Kit arm64;", "Kit x86_64;", "run arm64;", "run x86_64;"})
      CHECK_CONTAINS(getCompiled(result.out), step);

    CHECK(util::isRegularFile(dir + "/build/" + configuration + "/run"));
  }

  // The configurations have the same titles for the steps, but not the same
  // state.
  for (const char *configuration : {"Debug", "Release", "Debug"}) {
    ut::Context context(configuration);
    // -jobs is in the arguments of swiftc.
    const ut::RunResult result =
        build(dir, "run", {"-configuration", configuration, "-jobs", "3"});
    CHECK_EQ(result.exitCode, 0);
    CHECK(!hasSteps(result.out));
  }
}

TEST("the places of Swift modules and headers") {
  const std::string dir = harness::copyProject("swift");
  const ut::RunResult result = build(dir, "run", DebugArm64);
  REQUIRE(result.exitCode == 0);
  const std::string products = dir + "/build/Debug";
  const std::string triple = "/arm64-apple-macos.swiftmodule";

  for (const char *path :
       {"/Lib.swiftmodule", "/run.swiftmodule",
        "/Kit.framework/Versions/A/Modules/Kit.swiftmodule",
        // Through the links of the framework.
        "/Kit.framework/Modules/Kit.swiftmodule"})
    CHECK(util::isRegularFile(products + path + triple));

  CHECK(util::isRegularFile(dir + "/Dep/build/Debug/Dep.swiftmodule" +
                            triple));
  CHECK(!util::pathExists(products + "/Kit.swiftmodule"));
  CHECK(util::isRegularFile(products + "/Kit.framework/Headers/Kit-Swift.h"));
  CHECK(util::isRegularFile(dir + "/build/swift.build/Debug/Lib.build/"
                                  "DerivedSources/Lib-Swift.h"));

  // Only the targets that need Dep look into the products of its project.
  const std::string log = harness::readToolLog("swiftc");
  const std::string other =
      "-I " + dir + "/Dep/build/Debug -F " + dir + "/Dep/build/Debug ";

  for (const std::string name : {"Lib", "Kit", "run"}) {
    ut::Context context(name);
    const size_t start = log.find(" -module-name " + name + " ");
    REQUIRE(start != std::string::npos);
    const std::string line = log.substr(start, log.find('\n', start) - start);
    const bool needs = name == "Kit" || name == "run";
    CHECK_EQ(line.find(other) != std::string::npos, needs);
  }

  // The linker finds the libraries that the objects name.
  CHECK_CONTAINS(harness::readToolLog("clang"), "/swift/macosx -L");
}

// Measured with Xcode 27.3.
TEST("two targets with one Swift module") {
  const std::string dir = harness::copyProject("swift");
  const std::string project = dir + "/swift.xcodeproj/project.pbxproj";
  const std::string name = "PRODUCT_NAME = \"$(TARGET_NAME)\";";
  // The settings for Debug of Lib and mixed.
  const struct {
    const char *id;
    const char *arch;
  } configurations[] = {{"0DE02AF6865144091716C174", "arm64"},
                        {"F9002ABC20A6E5741D48E4EC", "x86_64"}};
  std::string text = getContent(project);

  for (const auto &configuration : configurations) {
    const size_t start =
        text.find(name, text.find(std::string(configuration.id) + " = {"));
    REQUIRE(start != std::string::npos);
    text.insert(start, std::string("SWIFT_MODULE_NAME = Same; ARCHS = ") +
                           configuration.arch + "; ");
  }

  REQUIRE(ut::writeFile(project, text));
  const Args args = {"-target", "mixed", "-configuration", "Debug"};
  ut::RunResult result = build(dir, "Lib", args);
  CHECK_EQ(result.err, "");
  REQUIRE(result.exitCode == 0);
  const std::string module = dir + "/build/Debug/Same.swiftmodule/";
  CHECK(util::isRegularFile(module + "arm64-apple-macos.swiftmodule"));
  CHECK(util::isRegularFile(module + "x86_64-apple-macos.swiftmodule"));

  edit(project, "ARCHS = x86_64;", "ARCHS = \"arm64 x86_64\";");
  result = build(dir, "Lib", args);
  CHECK_EQ(result.exitCode, 65);
  CHECK_CONTAINS(result.out, "error: Multiple commands produce '" + module +
                                 "arm64-apple-macos.swiftmodule': target "
                                 "'mixed' and target 'Lib'\n");
  CHECK_EQ(getCompiled(result.out), "");
}

TEST("the link of Swift objects") {
  const std::string dir = harness::copyProject("swift");
  Args args = DebugArm64;
  args.push_back("LD_RUNPATH_SEARCH_PATHS=@executable_path");
  REQUIRE(build(dir, "run", args).exitCode == 0);
  const std::string log = harness::readToolLog("clang");
  const size_t start = log.rfind("\nclang ");
  const std::string line =
      log.substr(start == std::string::npos ? 0 : start + 1);

  // The runpath of the system comes before those of the target.
  CHECK_CONTAINS(line, "-Xlinker -rpath -Xlinker /usr/lib/swift -Xlinker "
                       "-rpath -Xlinker @executable_path ");
  CHECK_CONTAINS(line, "-fobjc-link-runtime -L");
  CHECK_CONTAINS(line, "/swift/macosx -L" + harness::fakeSDKPath("macosx") +
                           "/usr/lib/swift -Xlinker -add_ast_path -Xlinker " +
                           dir + "/build/swift.build/Debug/run.build/"
                                 "Objects-normal/arm64/run.swiftmodule ");
}

TEST("the link of a target with only Swift sources gets the options of all "
     "languages") {
  const std::string dir = harness::copyProject("swift");
  const ut::RunResult result =
      build(dir, "run", {"CLANG_COVERAGE_MAPPING=YES", "-dry-run"});
  REQUIRE(result.exitCode == 0);
  const size_t link = result.out.find("/run.LinkFileList -");
  REQUIRE(link != std::string::npos);
  CHECK_CONTAINS(result.out.substr(link, result.out.find('\n', link) - link),
                 " -fprofile-instr-generate ");
}

TEST("the Swift runtime of the libraries that a target links") {
  const std::string dir = harness::copyProject("swift");
  const std::string swiftDir = "/swift/macosx -L";
  const auto getLink = []() {
    const std::string log = harness::readToolLog("clang");
    const size_t start = log.rfind("\nclang ");
    return log.substr(start == std::string::npos ? 0 : start + 1);
  };

  // A Swift library of the build.
  REQUIRE(build(dir, "objcuse", DebugArm64).exitCode == 0);
  CHECK_CONTAINS(getLink(), swiftDir);
  // Only targets with Swift sources get the rest.
  CHECK_NOT_CONTAINS(getLink(), "-add_ast_path");
  CHECK_NOT_CONTAINS(getLink(), "/usr/lib/swift -Xlinker -rpath");

  // Libraries that are not built here: with the autolink entry of Swift and
  // without.
  const std::string library = dir + "/Vendor/libPre.a";
  const std::string header = "!<arch>\n";

  for (const bool swift : {false, true}) {
    ut::Context context(swift ? "Swift" : "C");
    REQUIRE(ut::writeFile(library, header + (swift ? "-lswiftCore" : "-lc")));
    REQUIRE(util::removeTree(dir + "/build"));
    Args vendor = DebugArm64;
    vendor.push_back("LIBRARY_SEARCH_PATHS=Vendor");
    REQUIRE(build(dir, "vendored", vendor).exitCode == 0);
    CHECK_EQ(getLink().find(swiftDir) != std::string::npos, swift);
  }

  // Also if a setting names it.
  Args args = DebugArm64;
  args.push_back("OTHER_LDFLAGS=-LVendor -lOther");
  REQUIRE(ut::writeFile(library, header + "-lc"));
  REQUIRE(ut::writeFile(dir + "/Vendor/libOther.a", header + "__swift5_"));
  REQUIRE(util::removeTree(dir + "/build"));
  REQUIRE(build(dir, "vendored", args).exitCode == 0);
  CHECK_CONTAINS(getLink(), swiftDir);
}

// Libraries that the linker takes, however the command names them.
TEST("the Swift runtime of libraries that the options of a link name") {
  const std::string dir = harness::copyProject("swift");
  const std::string header = "!<arch>\n";
  REQUIRE(ut::writeFile(dir + "/Vendor/libPre.a", header + "-lc"));
  REQUIRE(ut::writeFile(dir + "/Vendor/libOther.a", header + "__swift5_"));
  REQUIRE(ut::writeFile(dir + "/Vendor/c/libOther.a", header + "-lc"));
  REQUIRE(ut::writeFile(dir + "/Vendor/Other.framework/Other",
                        header + "__swift5_"));

  // Universal files whose x86_64 slice alone, or arm64 slice alone, has
  // Swift objects.
  // The two slices have these CPU types and subtypes.
  const auto makeUniversal = [](uint32_t first, uint32_t firstSubtype,
                                uint32_t second, uint32_t secondSubtype,
                                uint32_t swiftSubtype, uint32_t swiftCPU) {
    std::string file;
    const auto add = [&file](uint32_t value) {
      for (int shift = 24; shift >= 0; shift -= 8)
        file += static_cast<char>(value >> shift);
    };

    add(0xcafebabe);
    add(2);
    uint32_t offset = 48;

    const std::pair<uint32_t, uint32_t> slices[] = {{first, firstSubtype},
                                                    {second, secondSubtype}};

    for (const auto &each : slices) {
      for (const uint32_t field : {each.first, each.second, offset, 16u, 0u})
        add(field);

      offset += 16;
    }

    for (const auto &each : slices) {
      std::string slice =
          each.first == swiftCPU && each.second == swiftSubtype ? "__swift5_"
                                                                : "-lc";
      slice.resize(16);
      file += slice;
    }

    return file;
  };

  const uint32_t intel = 0x1000007, arm = 0x100000c;
  REQUIRE(ut::writeFile(dir + "/Vendor/libIntel.a",
                        makeUniversal(intel, 3, arm, 0, 3, intel)));
  REQUIRE(ut::writeFile(dir + "/Vendor/libArm.a",
                        makeUniversal(intel, 3, arm, 0, 0, arm)));
  // arm64 and arm64e, with the capability bits of Xcode's arm64e slices.
  REQUIRE(ut::writeFile(dir + "/Vendor/libArm64e.a",
                        makeUniversal(arm, 0, arm, 0x80000002, 0x80000002,
                                      arm)));

  struct Case {
    const char *paths, *flags;
    bool swift;
  };
  const Case cases[] = {
      {"Vendor", "-Wl,-force_load,Vendor/libOther.a", true},
      {"Vendor", "-Xlinker -force_load -Xlinker Vendor/libOther.a", true},
      {"", "-L Vendor -lOther", true},
      {"Vendor", "-F Vendor -framework Other", true},
      // The first directory with the library wins.
      {"Vendor/c Vendor", "-lOther", false},
      {"Vendor Vendor/c", "-lOther", true},
      {"Vendor", "-lIntel", false},
      {"Vendor", "-lArm", true},
      {"Vendor", "-lArm64e", false},
  };

  for (const Case &item : cases) {
    ut::Context context(std::string(item.paths) + " " + item.flags);
    Args args = DebugArm64;
    args.push_back(std::string("LIBRARY_SEARCH_PATHS=") + item.paths);
    args.push_back(std::string("OTHER_LDFLAGS=") + item.flags);
    REQUIRE(util::removeTree(dir + "/build"));
    REQUIRE(util::removeTree(harness::toolLog()));
    REQUIRE(build(dir, "vendored", args).exitCode == 0);
    CHECK_EQ(harness::readToolLog("clang").find("/swift/macosx -L") !=
                 std::string::npos,
             item.swift);
  }
}

TEST("the Swift runtime for the architectures that need it") {
  const std::string dir = harness::copyProject("swift");
  REQUIRE(ut::writeFile(dir + "/arm.xcconfig",
                        "EXCLUDED_SOURCE_FILE_NAMES[arch=x86_64] = "
                        "*.swift *.txt\n"));
  const Args args = {"-configuration", "Debug", "ARCHS=arm64 x86_64",
                     "-xcconfig", "arm.xcconfig"};
  REQUIRE(build(dir, "objcuse", args).exitCode == 0);
  const std::string log = harness::readToolLog("clang");

  for (const std::string arch : {"arm64", "x86_64"}) {
    const size_t start = log.find("clang -Xlinker -reproducible -target " +
                                  arch + "-");
    REQUIRE(start != std::string::npos);
    const std::string line = log.substr(start, log.find('\n', start) - start);
    CHECK_EQ(line.find("/swift/macosx -L") != std::string::npos,
             arch == "arm64");
  }
}

// A static library can get Swift objects from the options of libtool.
TEST("the Swift runtime of what OTHER_LIBTOOLFLAGS adds to a library") {
  const std::string dir = harness::copyProject("swift");
  REQUIRE(ut::writeFile(dir + "/Vendor/libOther.a", "!<arch>\n__swift5_"));
  // Lib with a C source in place of its Swift sources.
  const std::string path = dir + "/swift.xcodeproj/project.pbxproj";
  std::string project = getContent(path);
  const std::string source = "lastKnownFileType = sourcecode.swift;\n"
                             "\t\t\tpath = Lib/A.swift;";
  const size_t at = project.find(source);
  REQUIRE(at != std::string::npos);
  project.replace(at, source.size(),
                  "lastKnownFileType = sourcecode.c.c;\n\t\t\tpath = Lib/A.c;");
  REQUIRE(ut::writeFile(path, project));
  REQUIRE(ut::writeFile(dir + "/Lib/A.c", "int lib(void) { return 1; }\n"));
  Args args = DebugArm64;
  args.push_back("EXCLUDED_SOURCE_FILE_NAMES=*.swift *.txt");
  args.push_back("OTHER_LIBTOOLFLAGS=Vendor/libOther.a");
  REQUIRE(build(dir, "objcuse", args).exitCode == 0);
  CHECK_CONTAINS(harness::readToolLog("clang"), "/swift/macosx -L");
}

TEST("a link of Swift that loads a library from @rpath") {
  const std::string dir = harness::copyProject("swift");
  // The header of a 64-bit Mach-O file with one LC_LOAD_DYLIB.
  std::string file;
  const std::string name = "@rpath/libswift_Concurrency.dylib";

  for (const uint32_t field : {0xfeedfacfu, 0x100000cu, 0u, 2u, 1u, 64u, 0u,
                               0u, 0xcu, 64u, 24u, 0u, 0u, 0u}) {
    for (int shift = 0; shift < 32; shift += 8)
      file += static_cast<char>(field >> shift);
  }

  file += name + std::string(40 - name.size(), '\0');
  REQUIRE(ut::writeFile(dir + "/linked", file));
  const Args env = {"FAKE_LINKED=" + dir + "/linked"};
  const ut::RunResult result = build(dir, "objcuse", DebugArm64, env);
  CHECK_EQ(result.exitCode, 0);
  CHECK_CONTAINS(result.out, "warning: " + dir + "/build/Debug/objcuse loads " +
                                 name + ", which");
  // Only linked images load libraries: the output of libtool is not read.
  CHECK_NOT_CONTAINS(result.out, "libLib.a loads");

  // The same image in a universal file.
  std::string universal;

  for (const uint32_t field : {0xcafebabeu, 1u, 0x100000cu, 0u, 28u,
                               static_cast<uint32_t>(file.size()), 0u}) {
    for (int shift = 24; shift >= 0; shift -= 8)
      universal += static_cast<char>(field >> shift);
  }

  REQUIRE(ut::writeFile(dir + "/linked", universal + file));
  REQUIRE(util::removeTree(dir + "/build"));
  CHECK_CONTAINS(build(dir, "objcuse", DebugArm64, env).out,
                 "objcuse loads " + name);
}

TEST("the module map of a Swift framework without headers") {
  const std::string dir = harness::copyProject("swift");
  Args args = DebugArm64;
  args.push_back("DEFINES_MODULE=YES");
  const ut::RunResult result = build(dir, "Kit", args);
  CHECK_EQ(result.err, "");
  CHECK_NOT_CONTAINS(result.out, "umbrella");
  REQUIRE(result.exitCode == 0);
  CHECK_EQ(getContent(dir + "/build/Debug/Kit.framework/Modules/"
                            "module.modulemap"),
           "framework module Kit {\n  header \"Kit-Swift.h\"\n}\n");

  // Without the header, Xcode warns as for other targets.
  REQUIRE(util::removeTree(dir + "/build"));
  args.push_back("SWIFT_INSTALL_OBJC_HEADER=NO");
  const ut::RunResult without = build(dir, "Kit", args);
  CHECK_CONTAINS(without.out, "no umbrella header could be found");
  CHECK(!util::pathExists(dir + "/build/Debug/Kit.framework/Modules/"
                                "module.modulemap"));
}

TEST("warnings about settings without an effect on a Swift target") {
  const std::string dir = harness::copyProject("swift");
  Args args = DebugArm64;
  args.push_back("SWIFT_ENABLE_EMBEDDED=YES");
  args.push_back("ENABLE_DEBUG_DYLIB=YES");
  const ut::RunResult result = build(dir, "run", args);
  CHECK_EQ(result.exitCode, 0);
  CHECK_CONTAINS(result.out, "warning: SWIFT_ENABLE_EMBEDDED has no effect, "
                             "swiftc does not get it (in target 'run' from "
                             "project 'swift')\n");
  // Only executables have a debug dylib in Xcode.
  const std::string dylib = "warning: ENABLE_DEBUG_DYLIB has no effect, the "
                            "executable is built as with NO (in target '";
  CHECK_CONTAINS(result.out, dylib + "run'");
  CHECK_NOT_CONTAINS(result.out, dylib + "Kit'");
}

TEST("the generated files of a build rule are inputs of the Swift compile") {
  const std::string dir = harness::copyProject("swift");
  const Args args = {"-target", "Lib", "-configuration", "Debug",
                     "ARCHS=arm64", "-jobs", "8"};
  // The step starts only when both are there, and it lists the source.
  edit(dir + "/swift.xcodeproj/project.pbxproj", "script = \"",
       "script = \"sleep 0.3\\n");
  ut::RunResult result = run(dir, args);
  CHECK_EQ(result.err, "");
  REQUIRE(result.exitCode == 0);
  CHECK(result.out.find("RuleScriptExecution") <
        result.out.find("SwiftDriver"));
  const std::string temp = dir + "/build/swift.build/Debug/Lib.build";
  CHECK_CONTAINS(getContent(temp + "/Objects-normal/arm64/Lib.SwiftFileList"),
                 temp + "/DerivedSources/Number.swift\n");
  CHECK_CONTAINS(getContent(temp + "/Objects-normal/arm64/Lib.LinkFileList"),
                 temp + "/Objects-normal/arm64/Number.o\n");

  // Also if the rule makes only the header.
  edit(dir + "/swift.xcodeproj/project.pbxproj",
       "$(DERIVED_FILE_DIR)/$(INPUT_FILE_BASE).swift",
       "$(DERIVED_FILE_DIR)/$(INPUT_FILE_BASE).txt");
  REQUIRE(util::removeTree(dir + "/build"));
  result = run(dir, args);
  CHECK_EQ(result.exitCode, 0);
  CHECK(result.out.find("RuleScriptExecution") <
        result.out.find("SwiftDriver"));

  REQUIRE(ut::writeFile(dir + "/Lib/Number.txt", "33\n"));
  setTime(dir + "/Lib/Number.txt", -50);
  result = run(dir, args);
  CHECK_EQ(result.exitCode, 0);
  CHECK_EQ(getCompiled(result.out), "Lib arm64;");
}

TEST("a file that a Swift module was made from makes its step run again") {
  const std::string dir = harness::copyProject("swift");
  const std::string header = dir + "/imported.h";
  REQUIRE(ut::writeFile(header, "\n"));
  setTime(header, -100);
  const Args env = {"FAKE_SWIFT_HEADER=" + header};

  for (const char *configuration : {"Debug", "Release"}) {
    ut::Context context(configuration);
    const Args args = {"-configuration", configuration, "ARCHS=arm64"};
    REQUIRE(build(dir, "Lib", args, env).exitCode == 0);
    CHECK(!hasSteps(build(dir, "Lib", args, env).out));
    setTime(header, configuration == std::string("Debug") ? -90 : -80);
    CHECK_EQ(getCompiled(build(dir, "Lib", args, env).out), "Lib arm64;");
  }
}

TEST("an unchanged Swift header is not written again") {
  const std::string dir = harness::copyProject("swift");
  const std::string header =
      dir + "/build/swift.build/Debug/Lib.build/DerivedSources/Lib-Swift.h";
  REQUIRE(build(dir, "Lib", DebugArm64).exitCode == 0);
  setTime(header, -100);
  int64_t before = 0, after = 0;
  REQUIRE(util::getModificationTime(header, before));

  REQUIRE(ut::writeFile(dir + "/Lib/B.swift", "func b() -> Int { 5 }\n"));
  setTime(dir + "/Lib/B.swift", -50);
  ut::RunResult result = build(dir, "Lib", DebugArm64);
  CHECK_EQ(getCompiled(result.out), "Lib arm64;");
  REQUIRE(util::getModificationTime(header, after));
  CHECK_EQ(after, before);

  REQUIRE(ut::writeFile(dir + "/Lib/B.swift", "@objc func b() {}\n"));
  setTime(dir + "/Lib/B.swift", -40);
  REQUIRE(build(dir, "Lib", DebugArm64).exitCode == 0);
  CHECK_CONTAINS(getContent(header), "@objc func b()");
}

TEST("a merged Swift header has the architectures of the last build") {
  const std::string dir = harness::copyProject("swift");
  const std::string header =
      dir + "/build/Debug/Kit.framework/Headers/Kit-Swift.h";
  const Args universal = {"-configuration", "Debug"};
  REQUIRE(build(dir, "Kit", universal).exitCode == 0);
  const std::string merged = getContent(header);
  CHECK_CONTAINS(merged, "__x86_64__");
  REQUIRE(build(dir, "Kit", DebugArm64).exitCode == 0);
  CHECK_NOT_CONTAINS(getContent(header), "__x86_64__");
  REQUIRE(build(dir, "Kit", universal).exitCode == 0);
  CHECK_EQ(getContent(header), merged);
  CHECK(!hasSteps(build(dir, "Kit", universal).out));
}

TEST("a build after a failed Swift compile starts from scratch") {
  const std::string dir = harness::copyProject("swift");
  const std::string object =
      dir + "/build/swift.build/Debug/Lib.build/Objects-normal/arm64/A.o";

  // The first build fails, and one after a good one.
  for (const int seconds : {-50, -40}) {
    ut::Context context(std::to_string(seconds));
    setTime(dir + "/Lib/B.swift", seconds);
    const ut::RunResult failed =
        build(dir, "Lib", DebugArm64, {"FAKE_FAIL=B.swift"});
    CHECK_EQ(failed.exitCode, 65);
    CHECK_CONTAINS(failed.out, "B.swift:1:1: error: fake failure\n");
    CHECK_NOT_CONTAINS(failed.out, "Libtool");

    CHECK_EQ(build(dir, "Lib", DebugArm64).exitCode, 0);
    CHECK_EQ(getContent(object), "object\n");
  }
}

TEST("a missing macro plugin is explained after the errors of swiftc") {
  const std::string dir = harness::copyProject("swift");
  const ut::RunResult failed =
      build(dir, "Lib", DebugArm64,
            {"FAKE_FAIL=B.swift",
             "FAKE_ERROR=plugin for module 'SwiftUIMacros' not found"});
  CHECK_EQ(failed.exitCode, 65);
  CHECK_CONTAINS(failed.out, "not found\nerror: the Swift toolchain has no "
                             "plugin for the macros of 'SwiftUIMacros', which "
                             "comes only with Xcode; ");
}

TEST("a Swift compile in another mode starts from scratch") {
  const std::string dir = harness::copyProject("swift") + "/Dep";
  const std::string object =
      dir + "/build/Dep.build/Debug/Dep.build/Objects-normal/arm64/Dep.o";
  Args whole = DebugArm64;
  whole.push_back("SWIFT_COMPILATION_MODE=wholemodule");
  REQUIRE(build(dir, "Dep", DebugArm64).exitCode == 0);

  // The record of the driver says that this one is up to date.
  for (const Args &args : {whole, DebugArm64}) {
    REQUIRE(ut::writeFile(object, "of the other mode\n"));
    REQUIRE(build(dir, "Dep", args).exitCode == 0);
    CHECK_EQ(getContent(object), "object\n");
  }
}

TEST("a Swift compile that does not write an output") {
  const std::string dir = harness::copyProject("swift");

  for (const char *file : {"/A.o", "/Lib.swiftdoc", "-emit-module.d"}) {
    ut::Context context(file);
    const ut::RunResult result = build(
        dir, "Lib", DebugArm64, {std::string("FAKE_SWIFT_SKIP=") + file});
    CHECK_EQ(result.exitCode, 65);
    CHECK_CONTAINS(result.out, "error: the command did not write ");
    CHECK_CONTAINS(result.out, std::string(file) + "\n");
    REQUIRE(util::removeTree(dir + "/build"));
  }
}

TEST("a Swift module that is not made any more is removed") {
  const std::string dir = harness::copyProject("swift");
  const std::string products = dir + "/build/Debug";
  const std::string module = products + "/Lib.swiftmodule";
  const Args universal = {"-configuration", "Debug"};
  REQUIRE(build(dir, "Lib", universal).exitCode == 0);
  CHECK(util::isRegularFile(module + "/x86_64-apple-macos.swiftmodule"));

  // Without an architecture.
  ut::RunResult result = build(dir, "Lib", DebugArm64);
  CHECK_EQ(result.exitCode, 0);
  CHECK_CONTAINS(result.out, "note: Removed stale file '" + module +
                                 "/x86_64-apple-macos.swiftmodule'\n");
  CHECK(!util::pathExists(module + "/x86_64-apple-macos.swiftmodule"));
  CHECK(!util::pathExists(module + "/Project/x86_64-apple-macos."
                                   "swiftsourceinfo"));
  CHECK(util::isRegularFile(module + "/arm64-apple-macos.swiftmodule"));

  // With another name.
  const std::string file = dir + "/swift.xcodeproj/project.pbxproj";
  Args renamed = DebugArm64;
  renamed.push_back("PRODUCT_MODULE_NAME=New");
  REQUIRE(build(dir, "Lib", renamed).exitCode == 0);
  CHECK(!util::pathExists(module + "/arm64-apple-macos.swiftmodule"));
  CHECK(!util::pathExists(module + "/Project"));
  CHECK(util::isRegularFile(products + "/New.swiftmodule/"
                                       "arm64-apple-macos.swiftmodule"));

  // Without Swift sources.
  const std::string from = "lastKnownFileType = sourcecode.swift;";

  for (int i = 0; i < 2; ++i) {
    std::string text = getContent(file);
    const std::string path = i ? "path = Lib/B.swift;" : "path = Lib/A.swift;";
    const size_t end = text.find(path);
    REQUIRE(end != std::string::npos);
    const size_t start = text.rfind(from, end);
    REQUIRE(start != std::string::npos);
    text.replace(start, from.size(), "lastKnownFileType = text;");
    REQUIRE(ut::writeFile(file, text));
  }

  edit(file, "$(DERIVED_FILE_DIR)/$(INPUT_FILE_BASE).swift",
       "$(DERIVED_FILE_DIR)/$(INPUT_FILE_BASE).txt");
  REQUIRE(ut::writeFile(products + "/New.swiftmodule/mine", ""));
  CHECK_EQ(build(dir, "Lib", DebugArm64).exitCode, 0);
  CHECK(!util::pathExists(products + "/New.swiftmodule/"
                                     "arm64-apple-macos.swiftmodule"));
  CHECK(util::pathExists(products + "/New.swiftmodule/mine"));
}

TEST("clean of a scheme removes a Swift module with an old name") {
  const std::string dir = harness::copyProject("swift");
  const Args scheme = {"-scheme", "Lib", "SYMROOT=" + dir + "/out",
                       "OBJROOT=" + dir + "/out", "ARCHS=arm64"};
  Args renamed = scheme;
  renamed.push_back("PRODUCT_MODULE_NAME=Old");
  const std::string old = dir + "/out/Debug/Old.swiftmodule";
  ut::RunResult result = run(dir, renamed);
  CHECK_EQ(result.err, "");
  REQUIRE(result.exitCode == 0);
  const std::string file = old + "/arm64-apple-macos.swiftmodule";
  REQUIRE(util::isRegularFile(file));
  Args clean = scheme;
  clean.push_back("clean");
  result = run(dir, clean);
  CHECK_EQ(result.err, "");
  CHECK_EQ(result.exitCode, 0);
  CHECK(!util::pathExists(file));
  CHECK(!util::pathExists(old + "/Project"));

  // A directory in the place of a file of the module is not from a build.
  REQUIRE(run(dir, renamed).exitCode == 0);
  REQUIRE(util::removeTree(file));
  REQUIRE(util::makeDirectories(file));
  REQUIRE(ut::writeFile(file + "/mine", ""));

  for (const Args &args : {clean, renamed}) {
    Args again = args;

    if (args == renamed)
      again.push_back("clean");

    REQUIRE(run(dir, again).exitCode == 0);
    CHECK(util::pathExists(file + "/mine"));
  }
}

TEST("clean of a scheme leaves the Swift module of another target") {
  const std::string dir = harness::copyProject("swift");
  Args args = {"-scheme", "Lib", "SYMROOT=" + dir + "/out",
               "OBJROOT=" + dir + "/out", "ARCHS=arm64"};
  REQUIRE(run(dir, args).exitCode == 0);
  const std::string module =
      dir + "/out/Debug/Lib.swiftmodule/arm64-apple-macos.swiftmodule";
  // As a target with the same module name records it.
  const std::string state = dir + "/out/XCBuildData/osxcross-build-state.txt";
  REQUIRE(ut::writeFile(state, getContent(state) + "file 0123 " + module +
                                   "\n"));
  args.push_back("clean");
  const ut::RunResult result = run(dir, args);
  CHECK_EQ(result.err, "");
  CHECK_EQ(result.exitCode, 0);
  CHECK(util::isRegularFile(module));
  CHECK(!util::pathExists(dir + "/out/Debug/Lib.swiftmodule/Project"));
}

TEST("clean leaves a directory with the name of one in a Swift module") {
  const std::string dir = harness::copyProject("tool");
  const std::string root = dir + "/Project/build";
  const Args args = {"-target", "tool", "SYMROOT=" + root, "OBJROOT=" + root};
  REQUIRE(run(dir, args).exitCode == 0);
  Args clean = args;
  clean.push_back("clean");
  const ut::RunResult result = run(dir, clean);
  CHECK_EQ(result.err, "");
  CHECK_EQ(result.exitCode, 0);
  CHECK(!util::pathExists(root));
  CHECK(util::isDirectory(dir + "/Project"));
}

TEST("an installed Swift framework") {
  const std::string dir = harness::copyProject("swift");
  Args args = DebugArm64;
  args.push_back("DSTROOT=" + dir + "/dst");
  args.push_back("INSTALL_PATH=/L");
  args.push_back("install");
  const ut::RunResult result = build(dir, "Kit", args);
  CHECK_EQ(result.err, "");
  REQUIRE(result.exitCode == 0);
  CHECK(util::isRegularFile(
      dir + "/dst/L/Kit.framework/Versions/A/Modules/Kit.swiftmodule/"
            "arm64-apple-macos.swiftmodule"));
  // Where the targets that import it look; that of a library stays there.
  CHECK(util::isRegularFile(dir + "/build/Debug/Lib.swiftmodule/"
                                  "arm64-apple-macos.swiftmodule"));
  CHECK(!util::pathExists(dir + "/dst/L/Lib.swiftmodule"));
}

TEST("Swift and Objective-C sources in one target") {
  const std::string dir = harness::copyProject("swift");
  Args args = DebugArm64;
  args.push_back("SWIFT_OBJC_BRIDGING_HEADER=mixed/mixed-Bridging-Header.h");
  ut::RunResult result = build(dir, "mixed", args);
  CHECK_EQ(result.err, "");
  REQUIRE(result.exitCode == 0);
  const std::string swiftc = harness::readToolLog("swiftc");
  CHECK_CONTAINS(swiftc, " -import-objc-header " + dir +
                             "/mixed/mixed-Bridging-Header.h ");

  // Sources with the same name have objects of their own.
  const std::string temp = dir + "/build/swift.build/Debug/mixed.build";
  const std::string list =
      getContent(temp + "/Objects-normal/arm64/mixed.LinkFileList");
  CHECK_NOT_CONTAINS(list, "/Parser.o");
  CHECK_EQ(std::count(list.begin(), list.end(), '\n'), 2);
  CHECK(!hasSteps(build(dir, "mixed", args).out));

  // Another interface of the Swift sources compiles the others again,
  // another function body does not.
  setTime(dir + "/mixed/Parser.swift", 10);
  result = build(dir, "mixed", args);
  CHECK_EQ(getCompiled(result.out), "mixed arm64;");
  CHECK_NOT_CONTAINS(result.out, "CompileC ");
  edit(dir + "/mixed/Parser.swift", "public func",
       "@objc class A {}\npublic func");
  setTime(dir + "/mixed/Parser.swift", 20);
  CHECK_CONTAINS(build(dir, "mixed", args).out, "CompileC ");

  // Another bridging header compiles only the Swift sources again.
  setTime(dir + "/mixed/mixed-Bridging-Header.h", 30);
  result = build(dir, "mixed", args);
  CHECK_EQ(getCompiled(result.out), "mixed arm64;");
  CHECK_NOT_CONTAINS(result.out, "CompileC ");
}

TEST("the Objective-C sources wait for the Swift header") {
  const std::string dir = harness::copyProject("swift");
  REQUIRE(build(dir, "mixed", DebugArm64, {"FAKE_SWIFT_SLEEP=1"}).exitCode ==
          0);
  const std::string log = getContent(harness::toolLog());
  const size_t end = log.find("swiftc end\n");
  REQUIRE(end != std::string::npos);
  CHECK(log.find("/mixed/Parser.m -o ") > end);
}

TEST("a script writes the bridging header") {
  // The build of the project works for a script before Compile Sources. After
  // it, Xcode 27.3 does not find the header either.
  for (const bool before : {true, false}) {
    ut::Context context(before ? "before" : "after");
    // Xcode compares the paths without "." and "..".
    const char *const file =
        "./build/swift.build/Debug/mixed.build/x/../DerivedSources/b.h";
    const std::string dir = harness::copyProject("swift");
    const std::string project = dir + "/swift.xcodeproj/project.pbxproj";
    const std::string sources = "EE2A4100E7AABA0FC4D930DE,";
    const std::string script = "5C0000000000000000000001,";
    edit(project, sources,
         before ? script + " " + sources : sources + " " + script);
    edit(project, "\t\tEE2A4100E7AABA0FC4D930DE = {",
         "\t\t5C0000000000000000000001 = {isa = PBXShellScriptBuildPhase; "
         "files = (); inputPaths = (); "
         "outputPaths = (\"$(DERIVED_FILE_DIR)/b.h\"); "
         "shellPath = /bin/sh; "
         "shellScript = \"touch \\\"$SCRIPT_OUTPUT_FILE_0\\\"\";};\n"
         "\t\tEE2A4100E7AABA0FC4D930DE = {");
    Args args = DebugArm64;
    args.push_back(std::string("SWIFT_OBJC_BRIDGING_HEADER=") + file);
    const ut::RunResult result = build(dir, "mixed", args);

    if (before) {
      CHECK_EQ(result.exitCode, 0);
      CHECK_CONTAINS(getCompiled(result.out), "mixed arm64;");
    } else {
      CHECK_EQ(result.exitCode, 65);
      CHECK_CONTAINS(result.out, "/b.h', but a script phase after Compile "
                                 "Sources writes it (in target 'mixed'");
      CHECK_EQ(getCompiled(result.out), "");
    }
  }
}

TEST("the module maps of a framework with Objective-C headers") {
  // The project swift-mixed: a framework with Swift and Objective-C sources,
  // and a script after Compile Sources that lists its headers.
  const std::string umbrella = "framework module Fw {\n"
                               "  umbrella header \"Fw.h\"\n  export *\n\n"
                               "  module * { export * }\n}\n";
  const std::string file = "framework module Fw {\n"
                           "  umbrella header \"Fw.h\"\n}\n";
  const std::string swift = "\nmodule Fw.Swift {\n"
                            "  header \"Fw-Swift.h\"\n}\n";
  const std::string noSwift = "\nmodule Fw.__Swift {\n"
                              "  exclude header \"Fw-Swift.h\"\n}\n";

  for (const bool own : {false, true}) {
    ut::Context context(own ? "MODULEMAP_FILE" : "umbrella header");
    const std::string dir = harness::copyProject("swift-mixed");
    const std::string framework = dir + "/build/Debug/Fw.framework";
    const std::string temp = dir + "/build/swift-mixed.build/Debug/Fw.build";
    // The real swiftc names the map in the framework, also when an overlay
    // puts another one in its place.
    const Args env = {
        "FAKE_SWIFT_HEADER=" + framework + "/Modules/module.modulemap"};
    Args args = DebugArm64;

    if (own)
      args.push_back("MODULEMAP_FILE=Fw/my.modulemap");

    const ut::RunResult result = build(dir, "Fw", args, env);
    CHECK_EQ(result.err, "");
    REQUIRE(result.exitCode == 0);
    const std::string map = own ? file : umbrella;
    CHECK_EQ(getContent(framework + "/Modules/module.modulemap"),
             map + swift);
    CHECK_EQ(getContent(temp + "/unextended-module.modulemap"),
             map + noSwift);
    const std::string overlay = temp + "/unextended-module-overlay.yaml";
    CHECK_CONTAINS(harness::readToolLog("swiftc"),
                   " -import-underlying-module -Xcc -ivfsoverlay -Xcc " +
                       overlay + " ");
    CHECK_CONTAINS(getContent(overlay), temp + "/unextended-module.modulemap");
    CHECK_CONTAINS(getContent(overlay), framework + "/Headers\"");
    CHECK(!hasSteps(build(dir, "Fw", args, env).out));

    if (!own)
      continue;

    edit(dir + "/Fw/my.modulemap", "}", "  export *\n}");
    setTime(dir + "/Fw/my.modulemap", 10);
    CHECK_EQ(getCompiled(build(dir, "Fw", args, env).out), "Fw arm64;");
    CHECK_CONTAINS(getContent(framework + "/Modules/module.modulemap"),
                   "  export *\n}\n\nmodule Fw.Swift {");
  }
}

TEST("the interfaces of a mixed framework are checked with its Swift header") {
  for (const char *configuration : {"Debug", "Release"}) {
    ut::Context context(configuration);
    REQUIRE(util::removeTree(harness::toolLog()));
    const std::string dir = harness::copyProject("swift-mixed");
    Args args = DebugArm64;
    args.insert(args.end(), {"-configuration", configuration,
                             "BUILD_LIBRARY_FOR_DISTRIBUTION=YES"});
    const ut::RunResult result = build(dir, "Fw", args);
    CHECK_EQ(result.err, "");
    REQUIRE(result.exitCode == 0);
    CHECK_CONTAINS(harness::readToolLog("swiftc"),
                   " -no-verify-emitted-module-interface ");
    const size_t header = result.out.find("\nSwiftMergeGeneratedHeaders ");
    const size_t check =
        result.out.find("\nSwiftDriver\\ Interface\\ Verification Fw ");
    REQUIRE(header != std::string::npos);
    REQUIRE(check != std::string::npos);
    CHECK(header < check);
    CHECK(!hasSteps(build(dir, "Fw", args).out));
  }
}

// swiftc leaves the interfaces alone, but they import the module, too: with
// another function in it, a call in inlinable code can be ambiguous.
TEST("the interfaces are checked after a change in an imported module") {
  const std::string dir = harness::copyProject("swift-mixed");
  const std::string module = dir + "/Other.swiftmodule";
  REQUIRE(ut::writeFile(module, "1"));
  setTime(module, -10);
  Args args = DebugArm64;
  args.push_back("BUILD_LIBRARY_FOR_DISTRIBUTION=YES");
  const Args env = {"FAKE_SWIFT_HEADER=" + module};
  REQUIRE(build(dir, "Fw", args, env).exitCode == 0);
  setTime(module, -5);
  const ut::RunResult result = build(dir, "Fw", args, env);
  CHECK_EQ(getCompiled(result.out), "Fw arm64;");
  CHECK_CONTAINS(result.out, "\nSwiftDriver\\ Interface\\ Verification Fw ");
  CHECK(!hasSteps(build(dir, "Fw", args, env).out));
}

TEST("a link that reads the product of its own target runs once") {
  // Code that imports the private module of its own framework has the linker
  // read the framework.
  const std::string dir = harness::copyProject("swift-mixed");
  const Args env = {"FAKE_LINK_INPUT=" + dir +
                    "/build/Debug/Fw.framework/Fw"};
  REQUIRE(build(dir, "Fw", DebugArm64, env).exitCode == 0);
  CHECK(!hasSteps(build(dir, "Fw", DebugArm64, env).out));
}

TEST("the overlay has the headers of the targets that are built") {
  // A second target makes a product of the same name, as targets for other
  // platforms do; with -sdk they all share a products directory.
  const std::string dir = harness::copyProject("swift-mixed");
  const std::string project = dir + "/swift-mixed.xcodeproj/project.pbxproj";
  edit(project, "\t\t0744E4A8E89BFFA94F734643 = {",
       "\t\tAA0000000000000000000001 = {isa = XCBuildConfiguration; name = "
       "Release; buildSettings = {PRODUCT_NAME = Fw; DEFINES_MODULE = YES;};};"
       "\n\t\tAA0000000000000000000002 = {isa = XCConfigurationList; "
       "buildConfigurations = (AA0000000000000000000001); "
       "defaultConfigurationName = Release;};\n"
       "\t\tAA0000000000000000000003 = {isa = PBXNativeTarget; name = Other; "
       "productName = Fw; productType = "
       "\"com.apple.product-type.framework\"; "
       "productReference = CD7F1FF17A1B4F0FA510B9E9; buildPhases = "
       "(EA46E77D1865A54069CF8FAD, ACD2E906EE76A3F743082EF4); "
       "buildRules = (); dependencies = (); "
       "buildConfigurationList = AA0000000000000000000002;};\n"
       "\t\t0744E4A8E89BFFA94F734643 = {");
  edit(project, "0AC0040504ECAA445D71B0FD,\n\t\t\t);",
       "0AC0040504ECAA445D71B0FD,\n\t\t\t\tAA0000000000000000000003,"
       "\n\t\t\t);");
  const ut::RunResult result =
      build(dir, "Fw", {"-configuration", "Release", "-sdk", "macosx"});
  CHECK_EQ(result.err, "");
  REQUIRE(result.exitCode == 0);
  const size_t compile = result.out.find("\nCompileC ");
  REQUIRE(compile != std::string::npos);
  const size_t vfs = result.out.find(" -ivfsoverlay ", compile);
  REQUIRE(vfs != std::string::npos);
  const std::string overlay = getContent(result.out.substr(
      vfs + 14, result.out.find(' ', vfs + 14) - vfs - 14));
  CHECK_CONTAINS(overlay, "/Fw.build/module.modulemap");
  CHECK_NOT_CONTAINS(overlay, "/Other.build/");
}

TEST("the module maps after a build with another MODULEMAP_FILE") {
  const std::string dir = harness::copyProject("swift-mixed");
  const std::string map = getContent(dir + "/Fw/my.modulemap");
  REQUIRE(ut::writeFile(dir + "/Fw/b.modulemap", "// b\n" + map));
  const std::string built =
      dir + "/build/swift-mixed.build/Debug/Fw.build/";
  Args args = DebugArm64;
  args.push_back("");

  for (const char *name : {"my", "b", "my"}) {
    ut::Context context(name);
    args.back() = std::string("MODULEMAP_FILE=Fw/") + name + ".modulemap";
    REQUIRE(build(dir, "Fw", args).exitCode == 0);
    CHECK(!hasSteps(build(dir, "Fw", args).out));
    const std::string source =
        getContent(dir + "/Fw/" + name + ".modulemap");

    for (const char *file :
         {"module.modulemap", "unextended-module.modulemap"})
      CHECK_EQ(getContent(built + file).compare(0, source.size(), source), 0);
  }
}

TEST("a script writes the module map of a framework") {
  const std::string script = "49ADFD9357647652FD377BC4,";
  const struct {
    const char *setting;
    const char *file;
    const char *before; // the phase after the script; empty for the last one
  } cases[] = {
      {"MODULEMAP_FILE", "module.modulemap", "EA46E77D1865A54069CF8FAD,"},
      {"MODULEMAP_FILE", "module.modulemap", ""},
      {"MODULEMAP_PRIVATE_FILE", "module.private.modulemap",
       "EA46E77D1865A54069CF8FAD,"},
      {"MODULEMAP_PRIVATE_FILE", "module.private.modulemap", ""},
  };

  for (const auto &each : cases) {
    const std::string before = each.before;
    ut::Context context(each.setting + (" " + before));
    const std::string dir = harness::copyProject("swift-mixed");
    const std::string project = dir + "/swift-mixed.xcodeproj/project.pbxproj";
    edit(project, "headers.txt", "gen/./a.modulemap");
    edit(project, "shellScript = \"ls", "shellScript = \"echo v1 > "
                                        "$SCRIPT_OUTPUT_FILE_0\\nls");
    edit(project, "Headers\\\" > \\\"$SCRIPT_OUTPUT_FILE_0\\\"", "\\\"");

    if (!before.empty()) {
      edit(project, script, "");
      edit(project, before, script + " " + before);
    }

    Args args = DebugArm64;
    args.push_back(each.setting +
                   std::string("=build/swift-mixed.build/Debug/Fw.build/"
                               "DerivedSources/x/../gen/a.modulemap"));
    const ut::RunResult result = build(dir, "Fw", args);

    // A cycle in Xcode 27.3.
    if (before.empty()) {
      CHECK_EQ(result.exitCode, 65);
      CHECK_CONTAINS(result.out, "/gen/a.modulemap', but a script phase after "
                                 "Compile Sources writes it");
      continue;
    }

    REQUIRE(result.exitCode == 0);
    CHECK(!hasSteps(build(dir, "Fw", args).out));
    edit(project, "echo v1", "echo v2");
    CHECK_EQ(getCompiled(build(dir, "Fw", args).out), "Fw arm64;");
    CHECK_CONTAINS(getContent(dir + "/build/Debug/Fw.framework/Modules/" +
                              each.file),
                   "v2\n");
  }
}

TEST("a C source takes the place of a Swift source for one build") {
  const std::string dir = harness::copyProject("swift") + "/Dep";
  const std::string project = dir + "/Dep.xcodeproj/project.pbxproj";
  REQUIRE(ut::writeFile(dir + "/Dep.c", "int dep;\n"));
  REQUIRE(build(dir, "Dep", DebugArm64).exitCode == 0);
  edit(project, "Dep.swift;", "Dep.c;");
  edit(project, "sourcecode.swift;", "sourcecode.c.c;");
  CHECK_CONTAINS(build(dir, "Dep", DebugArm64).out, "CompileC ");
  edit(project, "Dep.c;", "Dep.swift;");
  edit(project, "sourcecode.c.c;", "sourcecode.swift;");
  CHECK_EQ(getCompiled(build(dir, "Dep", DebugArm64).out), "Dep arm64;");
  CHECK(!hasSteps(build(dir, "Dep", DebugArm64).out));
}

TEST("the Swift header is in Headers when the other sources are compiled") {
  const std::string dir = harness::copyProject("swift-mixed");
  const ut::RunResult result = build(dir, "Fw", DebugArm64);
  REQUIRE(result.exitCode == 0);
  const std::string temp = dir + "/build/swift-mixed.build/Debug/";
  CHECK_EQ(getContent(temp + "Fw.build/DerivedSources/headers.txt"),
           "Fw-Swift.h\nFw.h\nFwOC.h\n");
  const size_t compile = result.out.find("\nCompileC ");
  REQUIRE(compile != std::string::npos);
  const std::string link = "\nSymLink " + dir + "/build/Debug/Fw.framework/";
  CHECK(result.out.find(link + "Headers ") < compile);
  CHECK(result.out.find(link + "Versions/Current ") < compile);

  // Clang gets the same identity for both paths of the header.
  const size_t vfs = result.out.find(" -ivfsoverlay ", compile) + 14;
  const std::string overlay = getContent(
      result.out.substr(vfs, result.out.find(' ', vfs) - vfs));
  CHECK_CONTAINS(overlay, "/Fw.framework/Headers/Fw-Swift.h");
}

// The paths that Xcode 27.3 writes for such a name.
TEST("a Swift header in a directory of the public headers") {
  const std::string dir = harness::copyProject("swift-mixed");
  Args args = DebugArm64;
  args.push_back("SWIFT_OBJC_INTERFACE_HEADER_NAME=sub/Fw-Swift.h");
  const ut::RunResult result = build(dir, "Fw", args);
  REQUIRE(result.exitCode == 0);
  const std::string framework = dir + "/build/Debug/Fw.framework/";
  const std::string temp = dir + "/build/swift-mixed.build/Debug/Fw.build";
  CHECK(util::isRegularFile(framework + "Versions/A/Headers/sub/Fw-Swift.h"));
  CHECK(!util::pathExists(framework + "sub"));
  CHECK_CONTAINS(getContent(temp + "/unextended-module-overlay.yaml"),
                 "\"sub/Fw-Swift.h\"");
  const size_t compile = result.out.find("\nCompileC ");
  REQUIRE(compile != std::string::npos);
  CHECK(result.out.find("\nSymLink " + framework + "Headers ") < compile);
  const size_t vfs = result.out.find(" -ivfsoverlay ", compile) + 14;
  const std::string overlay = getContent(
      result.out.substr(vfs, result.out.find(' ', vfs) - vfs));
  CHECK_CONTAINS(overlay, "/Fw.framework/Headers/sub/Fw-Swift.h");
}

TEST("frameworks whose Swift sources get other module arguments") {
  const std::string import = " -import-underlying-module ";
  const std::string unextended = "/unextended-module-overlay.yaml ";
  const std::string project = "/all-product-headers.yaml ";
  // Measured with Xcode 27.3.
  const struct {
    const char *setting;
    bool import, unextended, project;
    const char *map; // a part of the module map; empty without one
  } cases[] = {
      {"SWIFT_INSTALL_OBJC_HEADER=NO", true, false, true, "export * }\n}\n"},
      {"PRODUCT_MODULE_NAME=Other", false, false, true,
       "framework module Other {\n  header \"Other-Swift.h\"\n}\n"},
      {"DEFINES_MODULE=NO", false, false, false, ""},
      // Xcode does not pass the overlay of the project here; the module map
      // may not be in the framework yet.
      {"USE_HEADERMAP=NO", true, true, true, "\nmodule Fw.Swift {"},
      {"CLANG_ENABLE_MODULES=NO", true, true, true, "\nmodule Fw.Swift {"},
  };

  for (const auto &each : cases) {
    ut::Context context(each.setting);
    const std::string dir = harness::copyProject("swift-mixed");
    Args args = DebugArm64;
    args.push_back(each.setting);
    REQUIRE(build(dir, "Fw", args).exitCode == 0);
    const std::string log = harness::readToolLog("swiftc");
    const std::string swiftc = log.substr(log.rfind(" -module-name "));
    CHECK_EQ(swiftc.find(import) != std::string::npos, each.import);
    CHECK_EQ(swiftc.find(unextended) != std::string::npos, each.unextended);
    CHECK_EQ(swiftc.find(project) != std::string::npos, each.project);
    const std::string map =
        dir + "/build/Debug/Fw.framework/Modules/module.modulemap";
    CHECK_EQ(util::pathExists(map), *each.map != 0);

    if (*each.map)
      CHECK_CONTAINS(getContent(map), each.map);

    if (!each.unextended && *each.map)
      CHECK_NOT_CONTAINS(getContent(map), "module Fw.Swift");
  }
}

TEST("a framework with two names for its module") {
  const std::string dir = harness::copyProject("swift-mixed");
  Args args = DebugArm64;
  args.push_back("SWIFT_MODULE_NAME=FwSwift");
  const ut::RunResult result = build(dir, "Fw", args);
  CHECK_EQ(result.exitCode, 65);
  CHECK_CONTAINS(result.out, "error: SWIFT_MODULE_NAME is 'FwSwift' and "
                             "PRODUCT_MODULE_NAME 'Fw': ");
  // Without headers in the module map, Swift does not import it.
  edit(dir + "/swift-mixed.xcodeproj/project.pbxproj", "path = Fw/Fw.h;",
       "path = Fw/FwOC.h;");
  CHECK_EQ(build(dir, "Fw", args).exitCode, 0);
}

TEST("installhdrs of a framework with Swift sources") {
  const std::string dir = harness::copyProject("swift-mixed");
  Args args = DebugArm64;
  args.push_back("DSTROOT=" + dir + "/dst");
  args.push_back("INSTALL_PATH=/L");
  args.push_back("installhdrs");
  REQUIRE(build(dir, "Fw", args).exitCode == 0);
  const std::string version = dir + "/dst/L/Fw.framework/Versions/A";
  // As Xcode 27.3, without the header.
  CHECK_CONTAINS(getContent(version + "/Modules/module.modulemap"),
                 "header \"Fw-Swift.h\"");
  CHECK(util::pathExists(version + "/Headers/Fw.h"));
  CHECK(!util::pathExists(version + "/Headers/Fw-Swift.h"));
}

TEST("another step writes the header that swiftc generates") {
  // An error in Xcode 27.3 too.
  const struct {
    const char *from;
    const char *to;
    const char *producer;
  } cases[] = {
      {"path = Fw/FwOC.h;", "path = \"Fw/Fw-Swift.h\";", "CpHeader "},
      {"$(DERIVED_FILE_DIR)/headers.txt",
       "$(TARGET_BUILD_DIR)/$(PUBLIC_HEADERS_FOLDER_PATH)/Fw-Swift.h",
       "PhaseScriptExecution "},
  };

  for (const auto &each : cases) {
    ut::Context context(each.producer);
    const std::string dir = harness::copyProject("swift-mixed");
    REQUIRE(ut::writeFile(dir + "/Fw/Fw-Swift.h", ""));
    edit(dir + "/swift-mixed.xcodeproj/project.pbxproj", each.from, each.to);
    const ut::RunResult result = build(dir, "Fw", DebugArm64);
    CHECK_EQ(result.exitCode, 65);
    CHECK_CONTAINS(result.out,
                   "Multiple commands produce '" + dir +
                       "/build/Debug/Fw.framework/Versions/A/Headers/"
                       "Fw-Swift.h': '" +
                       each.producer);
    CHECK_EQ(getCompiled(result.out), "");
  }
}

TEST("a late script writes a header of a framework with Swift sources") {
  // Xcode 27.3 builds the framework if its module does not have the header.
  const std::string late = "/Fw/FwOC.h', but a script phase after Compile "
                           "Sources writes it";
  const std::string error = "error: the Swift sources need '";
  const std::string warning = "warning: the Swift sources may need '";
  const struct {
    const char *name;
    const char *umbrella;
    const char *map; // of the project, empty without one
    const char *setting;
    const std::string message;
  } cases[] = {
      {"umbrella", "#pragma once\n # import <Fw/FwOC.h> // x\n", "", "",
       error},
      {"other", "#import <Foundation/Foundation.h>\n// FwOC.h\n", "", "", ""},
      {"map", "", "framework module Fw {\n  header \"FwOC.h\"\n}\n",
       "MODULEMAP_FILE=Fw/late.modulemap", error},
      {"map through a header", "#include \"FwOC.h\"\n",
       "framework module Fw { umbrella header \"Fw.h\" }",
       "MODULEMAP_FILE=Fw/late.modulemap", error},
      {"other map", "", "framework module Fw { header \"Fw.h\" }",
       "MODULEMAP_FILE=Fw/late.modulemap", ""},
      {"directory", "", "framework module Fw { umbrella \"Headers\" }",
       "MODULEMAP_FILE=Fw/late.modulemap", warning},
      {"private map", "", "framework module Fw_Private { header \"FwOC.h\" }",
       "MODULEMAP_PRIVATE_FILE=Fw/late.modulemap", warning},
      {"no Swift header", "", "", "DEFINES_MODULE=NO", ""},
      {"excluded", "",
       "framework module Fw { header \"Fw.h\" exclude header \"FwOC.h\" }",
       "MODULEMAP_FILE=Fw/late.modulemap", ""},
      {"textual and comments", "",
       "framework module Fw { textual header \"FwOC.h\" /* \"FwOC.h\" */ }",
       "MODULEMAP_FILE=Fw/late.modulemap", ""},
      {"requires", "",
       "framework module Fw { module A { requires x header \"FwOC.h\" } }",
       "MODULEMAP_FILE=Fw/late.modulemap", warning},
      {"another framework", "#import <Other/FwOC.h>\n", "", "", ""},
      {"name only", "#import <FwOC.h>\n", "", "", warning},
  };

  for (const auto &each : cases) {
    ut::Context context(each.name);
    const std::string dir = harness::copyProject("swift-mixed");
    edit(dir + "/swift-mixed.xcodeproj/project.pbxproj",
         "$(DERIVED_FILE_DIR)/headers.txt", "$(SRCROOT)/Fw/FwOC.h");
    REQUIRE(ut::writeFile(dir + "/Fw/Fw.h", each.umbrella));
    REQUIRE(ut::writeFile(dir + "/Fw/late.modulemap", each.map));
    Args args = DebugArm64;

    if (*each.setting)
      args.push_back(each.setting);

    const ut::RunResult result = build(dir, "Fw", args);
    CHECK_EQ(result.exitCode, each.message == error ? 65 : 0);
    const std::string log = result.out + result.err;

    if (each.message.empty())
      CHECK_NOT_CONTAINS(log, late);
    else
      CHECK_CONTAINS(log, each.message + dir + late);
  }
}

TEST("the names of the files of a Swift module") {
  const std::string dir = harness::copyProject("swift");
  Args args = DebugArm64;
  args.push_back("SWIFT_OBJC_INTERFACE_HEADER_NAME=sub/H.h");
  CHECK_EQ(build(dir, "Kit", args).exitCode, 0);
  CHECK(util::isRegularFile(dir + "/build/Debug/Kit.framework/Versions/A/"
                                  "Headers/sub/H.h"));

  for (const char *setting :
       {"SWIFT_OBJC_INTERFACE_HEADER_NAME=../H.h",
        "SWIFT_OBJC_INTERFACE_HEADER_NAME=/H.h", "SWIFT_MODULE_NAME=../H"}) {
    ut::Context context(setting);
    args.back() = setting;
    const ut::RunResult result = build(dir, "Kit", args);
    CHECK_EQ(result.exitCode, 65);
    CHECK_CONTAINS(result.out, ", which is ");
    CHECK_EQ(getCompiled(result.out), "");
  }
}

TEST("a Swift source with the name of the files of the module") {
  // The second name is the same one for a file system that ignores case.
  for (const std::string name : {"Lib-primary", "lib-Primary"}) {
    ut::Context context(name);
    const std::string dir = harness::copyProject("swift");
    REQUIRE(rename((dir + "/Lib/B.swift").c_str(),
                   (dir + "/Lib/" + name + ".swift").c_str()) == 0);
    edit(dir + "/swift.xcodeproj/project.pbxproj", "Lib/B.swift",
         "\"Lib/" + name + ".swift\"");
    REQUIRE(build(dir, "Lib", DebugArm64).exitCode == 0);
    const std::string map =
        getContent(dir + "/build/swift.build/Debug/Lib.build/Objects-normal/"
                         "arm64/Lib-OutputFileMap.json");
    CHECK_CONTAINS(map, "/Lib-primary.swiftdeps\"");
    CHECK_CONTAINS(map, "/" + name + "-");
    CHECK_NOT_CONTAINS(map, "/lib-Primary.swiftdeps\"");
  }
}

TEST("a Swift target with a version source") {
  const std::string dir = harness::copyProject("swift");
  Args args = DebugArm64;
  args.push_back("VERSIONING_SYSTEM=apple-generic");
  args.push_back("CURRENT_PROJECT_VERSION=7");
  const ut::RunResult result = build(dir, "Kit", args);
  CHECK_EQ(result.err, "");
  REQUIRE(result.exitCode == 0);
  const std::string objects =
      dir + "/build/swift.build/Debug/Kit.build/Objects-normal/arm64/";
  CHECK_EQ(getContent(objects + "Kit.LinkFileList"),
           objects + "Kit_vers.o\n" + objects + "Kit.o\n");
}
