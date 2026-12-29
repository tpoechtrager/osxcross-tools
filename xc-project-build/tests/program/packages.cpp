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

// Swift packages, with a fake 'swift package' that copies a workspace state
// and the manifests of the project packages into place: the local package
// Pkg (a C target, a Swift target with resources, a dynamic product) and the
// remote package dep.

#include <string>
#include <vector>

#include <pwd.h>
#include <unistd.h>

#include "common/base/platform/sandbox.h"
#include "common/base/util/file.h"
#include "harness/program.h"
#include "harness/sdk.h"
#include "harness/toolchain.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

typedef std::vector<std::string> Args;

const char *const State =
    "{\"object\":{\"dependencies\":["
    "{\"packageRef\":{\"identity\":\"pkg\",\"kind\":\"fileSystem\","
    "\"location\":\"@DIR@/Pkg\"},\"state\":{\"name\":\"fileSystem\"},"
    "\"subpath\":\"pkg\"},"
    "{\"packageRef\":{\"identity\":\"dep\",\"kind\":\"remoteSourceControl\","
    "\"location\":\"https://example.invalid/dep.git\"},\"state\":{\"name\":"
    "\"sourceControlCheckout\",\"checkoutState\":{\"version\":\"1.0.0\"}},"
    "\"subpath\":\"dep\"}]},\"version\":7}";

// The fake swift next to the fake xcrun. It writes each call into the tool
// log.
void makeFakeSwift(const std::string &bin) {
  REQUIRE(ut::writeFile(
      bin + "/swift",
      "#!/bin/sh\n"
      "echo \"swift $*\" >> '" + harness::toolLog() + "'\n"
      // As SwiftPM of macOS, which refuses an empty SDKROOT.
      "[ \"${SDKROOT-unset}\" != '' ] || "
      "{ echo \"error: invalid absolute path ''\" >&2; exit 1; }\n"
      // On macOS, --disable-sandbox may come before the other arguments.
      "for arg; do\n"
      "  [ \"$arg\" = dump-package ] && { cat dump.json; exit 0; }\n"
      "done\n"
      "while [ $# -gt 0 ] && [ \"$1\" != --scratch-path ]; do shift; done\n"
      "scratch=$2\n"
      "if [ -n \"$FAKE_RESOLVE_ERROR\" ]; then\n"
      "  echo \"error: $FAKE_RESOLVE_ERROR\" >&2; exit 1\n"
      "fi\n"
      "mkdir -p \"$scratch/checkouts\"\n"
      "cp -R \"$FAKE_PROJECT/dep\" \"$scratch/checkouts/dep\"\n"
      "sed \"s|@DIR@|$FAKE_PROJECT|g\" \"$FAKE_PROJECT/state.json\" "
      "> \"$scratch/workspace-state.json\"\n"
      "[ -f Package.resolved ] || cp \"$FAKE_PROJECT/pins.json\" "
      "Package.resolved\n",
      0755));
}

ut::RunResult run(const std::string &dir, const Args &args,
                  const Args &env = {}) {
  const std::string bin = ut::tmpDir() + "/bin";

  if (!util::pathExists(bin)) {
    REQUIRE(harness::makeFakeToolchain() == bin);
    makeFakeSwift(bin);
  }

  REQUIRE(ut::writeFile(dir + "/state.json", State));
  const struct passwd *user = getpwuid(getuid());
  REQUIRE(user);
  Args environment = {"PATH=" + bin + ":/usr/bin:/bin",
                      std::string("USER=") + user->pw_name,
                      "FAKE_PROJECT=" + dir};
  environment.insert(environment.end(), env.begin(), env.end());
  return harness::runProgram(args, dir, environment);
}

Args scheme(const Args &more) {
  Args args = {"-project",         "App.xcodeproj", "-scheme", "App",
               "-derivedDataPath", "DD",            "ARCHS=arm64"};
  args.insert(args.end(), more.begin(), more.end());
  std::string reason;

  // Nothing of a package runs here.
  if (!platform::isSandboxAvailable(reason))
    args.push_back("-IDEPackageSupportDisableManifestSandbox=YES");

  return args;
}

const char *const Resolved =
    "/App.xcodeproj/project.xcworkspace/xcshareddata/swiftpm/"
    "Package.resolved";

} // unnamed namespace

TEST("targets of Swift packages are built and linked") {
  REQUIRE(util::removeTree(harness::toolLog()));
  const std::string dir = harness::copyProject("packages");
  const ut::RunResult result = run(dir, scheme({"build"}));
  CHECK_EQ(result.err, "");
  REQUIRE(result.exitCode == 0);
  CHECK_CONTAINS(result.out, "Resolve Package Graph");
  CHECK_CONTAINS(result.out, "  Dep: https://example.invalid/dep.git @ 1.0.0");
  CHECK(util::isRegularFile(dir + std::string(Resolved)));

  const std::string log = harness::readToolLog("clang");
  CHECK_CONTAINS(log, "-force_load " + dir + "/DD/Build/Products/Debug/"
                      "libCLib.a");
  CHECK_CONTAINS(log, "libLib.a");
  CHECK_CONTAINS(log, "libDep.a");
  CHECK_CONTAINS(log, "-framework Dyn");
  CHECK_CONTAINS(log, "PackageFrameworks");
  CHECK_CONTAINS(harness::readToolLog("swiftc"), "-package-name pkg");
  CHECK_CONTAINS(harness::readToolLog("swiftc"), "SWIFT_PACKAGE");
  CHECK_CONTAINS(harness::readToolLog("swiftc"),
                 "SWIFT_MODULE_RESOURCE_BUNDLE_AVAILABLE");
  CHECK(util::isRegularFile(
      dir + "/DD/Build/Products/Debug/App.app/Contents/Resources/"
            "Pkg_Lib.bundle/Contents/Resources/data.txt"));
}

TEST("clean with a scheme removes the products of packages") {
  const std::string dir = harness::copyProject("packages");
  const std::string products = dir + "/DD/Build/Products/Debug/";

  // Nothing was built, so there is nothing to resolve either.
  REQUIRE(util::removeTree(harness::toolLog()));
  CHECK_EQ(run(dir, scheme({"clean"})).exitCode, 0);
  CHECK_NOT_CONTAINS(harness::readToolLog("swift"), "swift package");

  REQUIRE(run(dir, scheme({"build"})).exitCode == 0);
  CHECK(util::pathExists(products + "libCLib.a"));
  const ut::RunResult result = run(dir, scheme({"clean"}));
  CHECK_EQ(result.err, "");
  CHECK_EQ(result.exitCode, 0);

  for (const char *name : {"libCLib.a", "libLib.a", "libDep.a",
                           "Pkg_Lib.bundle", "Lib.swiftmodule",
                           "PackageFrameworks/Dyn.framework"}) {
    ut::Context context(name);
    CHECK(!util::pathExists(products + name));
  }
}

TEST("-resolvePackageDependencies only resolves") {
  REQUIRE(util::removeTree(harness::toolLog()));
  const std::string dir = harness::copyProject("packages");
  const ut::RunResult result =
      run(dir, scheme({"-resolvePackageDependencies"}));
  REQUIRE(result.exitCode == 0);
  CHECK_CONTAINS(result.out, "Resolved source packages:");
  CHECK_EQ(harness::readToolLog("clang"), "");
  CHECK_CONTAINS(result.out, "resolved source packages: Dep, Pkg");
}

TEST("-disableAutomaticPackageResolution needs a Package.resolved") {
  const std::string dir = harness::copyProject("packages");
  const ut::RunResult result = run(
      dir, scheme({"-disableAutomaticPackageResolution", "build"}));
  CHECK(result.exitCode != 0);
  CHECK_CONTAINS(result.err, "a resolved file is required when automatic "
                             "dependency resolution is disabled");
}

TEST("a failure of SwiftPM ends the build with its message") {
  const std::string dir = harness::copyProject("packages");
  const ut::RunResult result =
      run(dir, scheme({"build"}), {"FAKE_RESOLVE_ERROR=no such version"});
  CHECK(result.exitCode != 0);
  CHECK_CONTAINS(result.err, "Could not resolve package dependencies");
  CHECK_CONTAINS(result.err, "no such version");
}

TEST("a target with a build tool plugin stops the build") {
  const std::string dir = harness::copyProject("packages");
  util::Bytes data;
  REQUIRE(util::readRegularFile(dir + "/dep/dump.json", data));
  std::string dump(data.begin(), data.end());
  const std::string::size_type at =
      dump.find("\"name\":\"Dep\",\"packageAccess\"");
  REQUIRE(at != std::string::npos);
  dump.insert(at, "\"pluginUsages\":[{\"plugin\":[\"Generate\",null]}],");
  REQUIRE(ut::writeFile(dir + "/dep/dump.json", dump));

  const ut::RunResult result = run(dir, scheme({"build"}));
  CHECK(result.exitCode != 0);
  CHECK_CONTAINS(result.err, "uses a build tool plugin, which is not "
                             "supported");
}

TEST("without a Swift toolchain packages are left out with a warning") {
  REQUIRE(harness::makeFakeToolchain() == ut::tmpDir() + "/bin");
  const std::string dir = harness::copyProject("packages");

  const ut::RunResult resolve =
      run(dir, scheme({"-resolvePackageDependencies"}));
  CHECK(resolve.exitCode != 0);
  CHECK_CONTAINS(resolve.err, "no Swift toolchain was found");

  const ut::RunResult build = run(dir, scheme({"-dry-run", "build"}));
  CHECK_CONTAINS(build.err, "Swift packages are not resolved");
}

namespace {

// Replaces one part of a file of the project.
void edit(const std::string &path, const std::string &part,
          const std::string &text) {
  util::Bytes data;
  REQUIRE(util::readRegularFile(path, data));
  std::string content(data.begin(), data.end());
  const std::string::size_type at = content.find(part);
  REQUIRE(at != std::string::npos);
  content.replace(at, part.size(), text);
  REQUIRE(ut::writeFile(path, content));
}

} // unnamed namespace

TEST("an XCFramework of a binary target is linked") {
  REQUIRE(util::removeTree(harness::toolLog()));
  const std::string dir = harness::copyProject("packages");
  const std::string framework = dir + "/dep/Bin.xcframework";
  REQUIRE(util::makeDirectories(framework + "/macos-arm64"));
  REQUIRE(ut::writeFile(framework + "/macos-arm64/libBin.a", "!<arch>\n"));
  REQUIRE(ut::writeFile(
      framework + "/Info.plist",
      "<?xml version=\"1.0\"?><plist version=\"1.0\"><dict>"
      "<key>AvailableLibraries</key><array><dict>"
      "<key>LibraryIdentifier</key><string>macos-arm64</string>"
      "<key>LibraryPath</key><string>libBin.a</string>"
      "<key>SupportedArchitectures</key><array><string>arm64</string></array>"
      "<key>SupportedPlatform</key><string>macos</string>"
      "</dict></array>"
      "<key>CFBundlePackageType</key><string>XFWK</string>"
      "<key>XCFrameworkFormatVersion</key><string>1.0</string>"
      "</dict></plist>"));
  edit(dir + "/dep/dump.json", "\"targets\":[{\"dependencies\":[]",
       "\"targets\":[{\"name\":\"Bin\",\"type\":\"binary\",\"path\":"
       "\"Bin.xcframework\"},{\"dependencies\":[{\"byName\":[\"Bin\",null]}]");

  const ut::RunResult result = run(dir, scheme({"build"}));
  CHECK_EQ(result.err, "");
  REQUIRE(result.exitCode == 0);
  CHECK_CONTAINS(harness::readToolLog("clang"), "-lBin");
}

TEST("a dynamic product in an Embed Frameworks phase is embedded") {
  const std::string dir = harness::copyProject("packages");
  const std::string project = dir + "/App.xcodeproj/project.pbxproj";
  edit(project,
       "buildPhases = (A00000000000000000000005, A00000000000000000000008",
       "buildPhases = (A00000000000000000000005, A00000000000000000000008, "
       "C00000000000000000000001");
  edit(project, "\t};\n\trootObject",
       "C00000000000000000000002 = {isa = PBXBuildFile; productRef = "
       "A0000000000000000000000A;};\n"
       "C00000000000000000000001 = {isa = PBXCopyFilesBuildPhase; dstPath = "
       "\"\"; dstSubfolderSpec = 10; files = (C00000000000000000000002);};\n"
       "\t};\n\trootObject");

  const ut::RunResult result = run(dir, scheme({"-dry-run", "build"}));
  REQUIRE(result.exitCode == 0);
  CHECK_CONTAINS(result.out, "App.app/Contents/Frameworks/Dyn.framework");
}

TEST("the resources of packages are copied into a WatchKit extension") {
  const std::string dir = harness::copyProject("packages");
  edit(dir + "/App.xcodeproj/project.pbxproj",
       "com.apple.product-type.application",
       "com.apple.product-type.watchkit2-extension");
  const ut::RunResult result = run(
      dir, scheme({"SDKROOT=watchos", "WATCHOS_DEPLOYMENT_TARGET=9.0",
                   "ARCHS=arm64_32", "CODE_SIGNING_ALLOWED=NO", "build"}));

  if (result.exitCode != 0)
    FAIL(result.out + result.err);

  CHECK_CONTAINS(result.out, "/App.appex/Pkg_Lib.bundle");
}

TEST("configurations with debug in their name build packages for debugging") {
  const std::string dir = harness::copyProject("packages");
  const std::string project = dir + "/App.xcodeproj/project.pbxproj";

  for (const char *name : {"MyDebugTest", "Staging"}) {
    edit(project, "name = Debug;", std::string("name = ") + name + ";");
    edit(project, "name = Debug;", std::string("name = ") + name + ";");
    REQUIRE(util::removeTree(harness::toolLog()));
    const ut::RunResult result =
        run(dir, scheme({"-configuration", name, "build"}));
    REQUIRE(result.exitCode == 0);
    CHECK_EQ(harness::readToolLog("clang").find("-DDEBUG=1") !=
                 std::string::npos,
             std::string(name) == "MyDebugTest");
    edit(project, std::string("name = ") + name + ";", "name = Debug;");
    edit(project, std::string("name = ") + name + ";", "name = Debug;");
  }
}
