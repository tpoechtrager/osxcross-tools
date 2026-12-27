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


// The Swift compiler of src/plan/swift-compiler.h, with the fake swiftc of
// the harness. The form of -print-target-info and the triples are those of
// Swift 6.4.

#include <string>
#include <vector>

#include "common/base/platform/process.h"
#include "common/base/util/file.h"
#include "harness/toolchain.h"
#include "plan/swift-compiler.h"
#include "settings/table.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

std::string join(const std::vector<std::string> &items) {
  std::string text;

  for (const std::string &item : items)
    text += (text.empty() ? "" : " ") + item;

  return text;
}

// The settings of a macOS target. The SDK is in the directory of the test,
// so that no other test asked about it.
settings::Table makeTable() {
  settings::Table table;
  table.push("SRCROOT", ut::tmpDir());
  table.push("SDKROOT", ut::tmpDir() + "/sdk");
  table.push("LLVM_TARGET_TRIPLE_OS_VERSION", "macos13.0");
  table.push("SWIFT_PLATFORM_TARGET_PREFIX", "macos");
  return table;
}

std::string getPath() {
  return harness::makeFakeToolchain() + ":/usr/bin:/bin";
}

} // unnamed namespace

TEST("the Swift compiler of xcrun") {
  ut::ScopedEnv path("PATH", getPath().c_str());
  const settings::Table table = makeTable();
  const std::string sdk = ut::tmpDir() + "/sdk";
  const plan::SwiftCompiler compiler =
      plan::getSwiftCompiler(table, "arm64");
  CHECK_EQ(compiler.error, "");
  CHECK_EQ(join(compiler.command), "xcrun --sdk " + sdk + " swiftc");
  CHECK_EQ(compiler.file, ut::tmpDir() + "/bin/swiftc");
  CHECK_EQ(compiler.version, "Swift version 6.4\n");
  CHECK_EQ(compiler.moduleTriple, "arm64-apple-macos");
  CHECK_EQ(join(compiler.runtimeLibraryPaths),
           ut::tmpDir() + "/bin/../swift/macosx /usr/lib/swift");

  // Each architecture has its own module triple; a compiler is asked once
  // for each triple.
  CHECK_EQ(plan::getSwiftCompiler(table, "x86_64").moduleTriple,
           "x86_64-apple-macos");
  CHECK_EQ(plan::getSwiftCompiler(table, "arm64").version, compiler.version);
  CHECK_EQ(harness::readToolLog("swiftc"),
           "swiftc --version (SDK " + sdk +
               ")\n"
               "swiftc -print-target-info -target arm64-apple-macos13.0 (SDK " +
               sdk +
               ")\n"
               "swiftc -print-target-info -target x86_64-apple-macos13.0 "
               "(SDK " +
               sdk + ")\n");
}

TEST("the module triple of a simulator") {
  ut::ScopedEnv path("PATH", getPath().c_str());
  settings::Table table = makeTable();
  table.push("LLVM_TARGET_TRIPLE_OS_VERSION", "ios16.0");
  table.push("SWIFT_PLATFORM_TARGET_PREFIX", "ios");
  table.push("LLVM_TARGET_TRIPLE_SUFFIX", "-simulator");
  CHECK_EQ(plan::getSwiftCompiler(table, "arm64").moduleTriple,
           "arm64-apple-ios-simulator");
  CHECK_CONTAINS(harness::readToolLog("swiftc"),
                 "-target arm64-apple-ios16.0-simulator");
}

TEST("a missing Swift compiler") {
  ut::ScopedEnv path("PATH", getPath().c_str());
  ut::ScopedEnv missing("FAKE_NO_SWIFT", "1");
  const plan::SwiftCompiler compiler =
      plan::getSwiftCompiler(makeTable(), "arm64");
  CHECK_EQ(compiler.error, "xcrun: cannot find the Swift toolchain");
  // Made from the settings, so that the build can still be planned.
  CHECK_EQ(compiler.moduleTriple, "arm64-apple-macos");
}

TEST("the version of the Swift compiler") {
  ut::ScopedEnv path("PATH", getPath().c_str());
  ut::ScopedEnv version("FAKE_SWIFT_VERSION", "6.5");
  CHECK_EQ(plan::getSwiftCompiler(makeTable(), "arm64").version,
           "Swift version 6.5\n");
}

TEST("SWIFT_EXEC names the compiler") {
  ut::ScopedEnv path("PATH", getPath().c_str());
  const std::string file = ut::tmpDir() + "/bin/swiftc";

  // A path, relative to SRCROOT.
  settings::Table table = makeTable();
  table.push("SWIFT_EXEC", "bin/swiftc");
  const plan::SwiftCompiler byPath = plan::getSwiftCompiler(table, "arm64");
  CHECK_EQ(byPath.error, "");
  CHECK_EQ(join(byPath.command), "bin/swiftc");
  CHECK_EQ(byPath.file, file);

  // A name that xcrun finds; xcrun gets the SDK. The fake xcrun has no
  // program of that name to run, so the compiler has an error.
  REQUIRE(ut::writeFile(ut::tmpDir() + "/bin/myswiftc", "#!/bin/sh\n", 0755));
  table.push("SWIFT_EXEC", "myswiftc");
  const plan::SwiftCompiler byName = plan::getSwiftCompiler(table, "arm64");
  CHECK_EQ(join(byName.command),
           "xcrun --sdk " + ut::tmpDir() + "/sdk myswiftc");
  CHECK_EQ(byName.file, ut::tmpDir() + "/bin/myswiftc");
  CHECK_EQ(byName.error, "fake xcrun: unknown tool myswiftc");

  table.push("SWIFT_EXEC", "bin/no-such-swiftc");
  CHECK_EQ(plan::getSwiftCompiler(table, "arm64").error,
           "not a program that can run");
}

TEST("SWIFT_EXEC of two projects names the compiler of each") {
  ut::ScopedEnv path("PATH", getPath().c_str());

  for (const char *name : {"one", "two"}) {
    const std::string root = ut::tmpDir() + "/" + name;
    REQUIRE(ut::writeFile(root + "/bin/swiftc",
                          std::string("#!/bin/sh\necho ") + name + "\n",
                          0755));
    settings::Table table = makeTable();
    table.push("SRCROOT", root);
    table.push("SWIFT_EXEC", "bin/swiftc");
    const plan::SwiftCompiler compiler =
        plan::getSwiftCompiler(table, "arm64");
    CHECK_EQ(compiler.file, root + "/bin/swiftc");
    CHECK_EQ(compiler.version, std::string(name) + "\n");
  }
}

TEST("the fake swiftc writes the outputs of the output file map") {
  const std::string bin = harness::makeFakeToolchain();
  const std::string dir = ut::tmpDir() + "/out dir";
  REQUIRE(ut::writeFile(
      dir + "/map.json",
      "{\"\": {\"dependencies\": \"" + dir + "/m.d\"},\n"
      " \"/s/a.swift\": {\"object\": \"" + dir + "/a.o\",\n"
      "  \"swift-dependencies\": \"" + dir + "/a.swiftdeps\"}}\n"));
  // The list has backslashes in front of spaces.
  REQUIRE(ut::writeFile(dir + "/a b.swift", ""));
  std::string source = dir + "/a b.swift";
  source.replace(source.find("out dir"), 7, "out\\ dir");
  source.replace(source.find("a b"), 3, "a\\ b");
  REQUIRE(ut::writeFile(dir + "/list", source + "\n"));
  std::string output;
  int exitCode = -1;
  REQUIRE(platform::captureOutput(
      {bin + "/swiftc", "-output-file-map", dir + "/map.json",
       "-emit-module-path", dir + "/mod/m.swiftmodule", "@" + dir + "/list"},
      output, exitCode));
  CHECK_EQ(exitCode, 0);
  CHECK(util::pathExists(dir + "/a.o"));
  CHECK(util::pathExists(dir + "/mod/m.swiftmodule"));
  std::string deps;
  CHECK(ut::readFile(dir + "/m.d", deps));
  CHECK_EQ(deps, "outputs: " + source + "\n");
}
