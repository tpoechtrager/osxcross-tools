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


// Module interfaces and library evolution, with the fake swiftc of
// harness/swift.h. The project swift is described in swift-build.cpp.

#include <string>
#include <vector>

#include <pwd.h>
#include <unistd.h>

#include "common/base/util/file.h"
#include "harness/program.h"
#include "harness/toolchain.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

typedef std::vector<std::string> Args;

ut::RunResult build(const std::string &dir, const std::string &target,
                    const Args &more) {
  const std::string bin = ut::tmpDir() + "/bin";

  // A new swiftc would make its steps run again.
  if (!util::pathExists(bin))
    REQUIRE(harness::makeFakeToolchain() == bin);

  // Installed files get the owner USER, and only the user itself can be that.
  const struct passwd *user = getpwuid(getuid());
  REQUIRE(user);
  Args args = {"-target", target};
  args.insert(args.end(), more.begin(), more.end());
  return harness::runProgram(args, dir,
                             {"PATH=" + bin + ":/usr/bin:/bin",
                              std::string("USER=") + user->pw_name});
}

// The run of swiftc for a module.
std::string getSwiftLine(const std::string &module) {
  const std::string log = harness::readToolLog("swiftc");
  const size_t start = log.find(" -module-name " + module + " ");
  REQUIRE(start != std::string::npos);
  return log.substr(start, log.find('\n', start) - start);
}

} // unnamed namespace

TEST("module interfaces of a distributed library") {
  for (const char *configuration : {"Debug", "Release"}) {
    ut::Context context(configuration);
    REQUIRE(util::removeTree(harness::toolLog()));
    const std::string dir = harness::copyProject("swift");
    const ut::RunResult result =
        build(dir, "Kit",
              {"-configuration", configuration,
               "BUILD_LIBRARY_FOR_DISTRIBUTION=YES"});
    CHECK_EQ(result.err, "");
    REQUIRE(result.exitCode == 0);
    const std::string products = dir + "/build/" + configuration;

    for (const std::string module :
         {"/Kit.framework/Modules/Kit.swiftmodule", "/Lib.swiftmodule"}) {
      for (const std::string arch : {"arm64", "x86_64"}) {
        const std::string base =
            products + module + "/" + arch + "-apple-macos";
        CHECK(util::isRegularFile(base + ".swiftinterface"));
        CHECK(util::isRegularFile(base + ".private.swiftinterface"));
        CHECK(util::isRegularFile(base + ".swiftmodule"));
      }
    }

    const std::string line = getSwiftLine("Kit");
    CHECK_CONTAINS(line, " -enable-library-evolution ");
    CHECK_CONTAINS(line, " -emit-module-interface-path ");
    CHECK_CONTAINS(line, " -emit-private-module-interface-path ");
    CHECK_CONTAINS(line, " -verify-emitted-module-interface ");

    if (std::string(configuration) == "Release") {
      CHECK_CONTAINS(line, " -emit-module-separately-wmo -disable-cmo");
      CHECK_NOT_CONTAINS(line, "-no-emit-module-separately-wmo");
    } else {
      CHECK_CONTAINS(line,
                     " -experimental-emit-module-separately -disable-cmo");
    }
  }
}

TEST("library evolution without interfaces, and the other way round") {
  const std::string dir = harness::copyProject("swift");
  const std::string module = dir + "/build/Release/Lib.swiftmodule/arm64-apple-"
                                   "macos";
  const Args release = {"-configuration", "Release", "ARCHS=arm64"};
  Args args = release;
  args.push_back("SWIFT_ENABLE_LIBRARY_EVOLUTION=YES");
  REQUIRE(build(dir, "Lib", args).exitCode == 0);
  CHECK(!util::pathExists(module + ".swiftinterface"));
  CHECK_CONTAINS(getSwiftLine("Lib"), " -enable-library-evolution ");
  CHECK_NOT_CONTAINS(getSwiftLine("Lib"), "module-interface");

  REQUIRE(util::removeTree(harness::toolLog()));
  args = release;
  args.push_back("SWIFT_EMIT_MODULE_INTERFACE=YES");
  REQUIRE(build(dir, "Lib", args).exitCode == 0);
  CHECK(util::isRegularFile(module + ".swiftinterface"));
  CHECK_NOT_CONTAINS(getSwiftLine("Lib"), "-enable-library-evolution");
  CHECK_CONTAINS(getSwiftLine("Lib"), " -no-emit-module-separately-wmo ");

  // Without the setting, the old interface goes away.
  REQUIRE(build(dir, "Lib", release).exitCode == 0);
  CHECK(!util::pathExists(module + ".swiftinterface"));
  CHECK(!util::pathExists(module + ".private.swiftinterface"));
}

TEST("the interfaces of one architecture") {
  const std::string dir = harness::copyProject("swift");
  const std::string file = dir + "/swift.xcodeproj/project.pbxproj";
  std::string text;
  REQUIRE(ut::readFile(file, text));
  const std::string from = "SWIFT_VERSION = 5.0;\n";
  const size_t release = text.rfind(from);
  REQUIRE(release != std::string::npos);
  text.insert(release + from.size(),
              "\"BUILD_LIBRARY_FOR_DISTRIBUTION[arch=arm64]\" = YES;\n");
  REQUIRE(ut::writeFile(file, text));

  REQUIRE(build(dir, "Lib", {"-configuration", "Release"}).exitCode == 0);
  const std::string module = dir + "/build/Release/Lib.swiftmodule/";
  CHECK(util::isRegularFile(module + "arm64-apple-macos.swiftinterface"));
  CHECK(!util::pathExists(module + "x86_64-apple-macos.swiftinterface"));
}

TEST("installhdrs of a Swift framework") {
  const std::string dir = harness::copyProject("swift");
  const std::string dst = dir + "/dst";
  const ut::RunResult result = build(
      dir, "Kit",
      {"installhdrs", "DSTROOT=" + dst, "SKIP_INSTALL=NO",
       "INSTALL_PATH=/Library/Frameworks", "DEFINES_MODULE=YES"});
  CHECK_EQ(result.err, "");
  REQUIRE(result.exitCode == 0);
  const std::string framework = dst + "/Library/Frameworks/Kit.framework";
  std::string map;
  REQUIRE(ut::readFile(framework + "/Modules/module.modulemap", map));
  CHECK_EQ(map, "framework module Kit {\n  header \"Kit-Swift.h\"\n}\n");
  // As with Xcode, neither the header nor the module is installed.
  CHECK(!util::pathExists(framework + "/Versions/A/Headers"));
  CHECK(!util::pathExists(framework + "/Versions/A/Modules/Kit.swiftmodule"));
  CHECK_EQ(harness::readToolLog("swiftc").find("-emit-module"),
           std::string::npos);
}

// The libraries of an archive are not installed, and their modules are
// imported from the directory of the products.
TEST("an archive of a program that imports libraries which are skipped") {
  const std::string dir = harness::copyProject("swift");
  const std::string archive = dir + "/out/run.xcarchive";
  const std::string data = dir + "/dd";
  const std::string bin = ut::tmpDir() + "/bin";
  REQUIRE(harness::makeFakeToolchain() == bin);
  const struct passwd *user = getpwuid(getuid());
  REQUIRE(user);
  const ut::RunResult result = harness::runProgram(
      {"-scheme", "run", "-archivePath", archive, "-derivedDataPath", data,
       "SKIP_INSTALL=YES", "archive"},
      dir,
      {"PATH=" + bin + ":/usr/bin:/bin",
       std::string("USER=") + user->pw_name});
  CHECK_EQ(result.err, "");
  REQUIRE(result.exitCode == 0);
  const std::string products =
      data + "/Build/Intermediates.noindex/ArchiveIntermediates/run/"
             "BuildProductsPath/Release";
  CHECK(util::isRegularFile(products +
                            "/Lib.swiftmodule/arm64-apple-macos.swiftmodule"));
  CHECK(!util::pathExists(archive + "/Products/Lib.swiftmodule"));
}
