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


// The sandbox for Package.swift, with a fake SwiftPM and a fake compiler: the
// "manifest" is a shell script, which the compiler copies to its output.
// scripts/manifest-sandbox.py does the same with a real Swift toolchain, and
// common/tests/base/platform/sandbox.cpp has the tests of the sandbox itself.

#include <string>
#include <vector>

#include "common/base/platform/sandbox.h"
#include "common/base/util/file.h"
#include "harness/program.h"
#include "harness/toolchain.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

typedef std::vector<std::string> Args;

const char *const DisableSandbox =
    "-IDEPackageSupportDisableManifestSandbox=YES";

std::string baseDir() { return util::getRealPath(ut::tmpDir()); }

// Calls the compiler and the manifest as SwiftPM does: the manifest is copied
// next to an overlay for the compiler, and it writes its result into a
// descriptor. In a repository, its path is /Package.swift.
const char *const FakeSwift =
    "#!/bin/sh\n"
    "[ \"$1 $4\" = 'package resolve' ] || exit 1\n"
    "bin=$(dirname \"$0\")\n"
    "work=$(mktemp -d)\n"
    "mkdir \"$work/overlay\" \"$work/output\"\n"
    "cp \"$FAKE_PACKAGE/Package.swift\" \"$work/overlay/manifest.swift\"\n"
    "echo \"$work/overlay/manifest.swift\" > \"$work/overlay/vfs.yaml\"\n"
    "\"${SWIFT_EXEC_MANIFEST:-$bin/swiftc}\" -vfsoverlay "
    "\"$work/overlay/vfs.yaml\" "
    "\"${FAKE_MANIFEST_DIR-$FAKE_PACKAGE}/Package.swift\" -o "
    "\"$work/output/pkg-manifest\" || exit 1\n"
    "cd \"$FAKE_PACKAGE\"\n"
    "\"$work/output/pkg-manifest\" -fileno 9 -context '{\"a b\"}' "
    "9> \"$work/result\"\n"
    "code=$?\n"
    "cat \"$work/result\"\n"
    "rm -r \"$work\"\n"
    "exit $code\n";

const char *const FakeCompiler =
    "#!/bin/sh\n"
    "[ \"$1\" = -vfsoverlay ] && [ \"$4\" = -o ] || exit 1\n"
    "case \"$*\" in *-DXC_PROJECT_BUILD_SANDBOX*) echo confined;; esac\n"
    "cp \"$(cat \"$2\")\" \"$5\" && chmod +x \"$5\"\n";

struct Package {
  std::string dir;
  std::string home;
};

Package makePackage(const std::string &manifest) {
  const std::string base = baseDir();
  const std::string bin = base + "/toolchain/usr/bin";
  Package package = {base + "/project/Pkg", base + "/home"};
  REQUIRE(util::makeDirectories(bin));
  REQUIRE(util::makeDirectories(package.home));
  REQUIRE(util::makeDirectories(package.dir));
  REQUIRE(util::makeDirectories(base + "/project/App.xcodeproj"));
  REQUIRE(ut::writeFile(bin + "/swift", FakeSwift, 0755));
  REQUIRE(ut::writeFile(bin + "/swiftc", FakeCompiler, 0755));
  REQUIRE(ut::writeFile(package.home + "/marker", "marker-text\n"));
  REQUIRE(ut::writeFile(package.dir + "/Package.swift",
                        "#!/bin/sh\nexec >&9 2>&1\n" + manifest));
  REQUIRE(ut::writeFile(
      base + "/project/App.xcodeproj/project.pbxproj",
      "// !$*UTF8*$!\n"
      "{archiveVersion = 1; objectVersion = 60; rootObject = A1; objects = {\n"
      "A1 = {isa = PBXProject; buildConfigurationList = A2; mainGroup = A4; "
      "targets = (); packageReferences = (A5);};\n"
      "A2 = {isa = XCConfigurationList; buildConfigurations = (A3);};\n"
      "A3 = {isa = XCBuildConfiguration; name = Release; buildSettings = "
      "{};};\n"
      "A4 = {isa = PBXGroup; children = (); sourceTree = \"<group>\";};\n"
      "A5 = {isa = XCLocalSwiftPackageReference; relativePath = Pkg;};\n"
      "};}\n"));
  return package;
}

// SwiftPM never gets as far as writing its state, so that every run fails.
std::string resolve(const Package &package, const Args &more = {},
                    const Args &env = {}) {
  REQUIRE(harness::makeFakeToolchain() == ut::tmpDir() + "/bin");
  Args args = {"-resolvePackageDependencies", "-project", "App.xcodeproj",
               "SWIFT_EXEC=" + baseDir() + "/toolchain/usr/bin/swiftc"};
  args.insert(args.end(), more.begin(), more.end());
  Args environment = {"PATH=" + ut::tmpDir() + "/bin:/usr/bin:/bin",
                      "HOME=" + package.home, "SECRET_TOKEN=token-text",
                      "FAKE_PACKAGE=" + package.dir};
  environment.insert(environment.end(), env.begin(), env.end());
  const ut::RunResult result =
      harness::runProgram(args, baseDir() + "/project", environment);
  return result.out + result.err;
}

void needSandbox() {
  std::string reason;

  if (!platform::isSandboxAvailable(reason))
    SKIP("no sandbox: " + reason);
}

} // unnamed namespace

TEST("Package.swift runs in a sandbox") {
  needSandbox();
  const Package package = makePackage(
      "echo \"arguments: $*\"\n"
      "echo \"package: $(cat data)\"\n"
      "echo \"home: $(cat '" + baseDir() + "/home/marker')\"\n"
      "echo \"link: $(cat link)\"\n"
      "echo \"token: $SECRET_TOKEN\"\n"
      "touch written '" + baseDir() + "/home/written' && echo wrote\n");
  REQUIRE(ut::writeFile(package.dir + "/data", "data-text\n"));
  REQUIRE(
      util::makeSymlink(package.home + "/marker", package.dir + "/link"));

  const std::string confined = resolve(package);
  CHECK_CONTAINS(confined, "confined");
  CHECK_CONTAINS(confined, "arguments: -fileno 9 -context {\"a b\"}\n");
  CHECK_CONTAINS(confined, "package: data-text");
  CHECK_EQ(confined.find("marker-text"), std::string::npos);
  CHECK_EQ(confined.find("token-text"), std::string::npos);
  CHECK_EQ(confined.find("wrote"), std::string::npos);
  CHECK(!util::pathExists(package.dir + "/written"));

  const std::string open = resolve(package, {DisableSandbox});
  CHECK_EQ(open.find("confined"), std::string::npos);
  CHECK_CONTAINS(open, "home: marker-text");
  CHECK_CONTAINS(open, "link: marker-text");
  CHECK_CONTAINS(open, "token: token-text");
  CHECK_CONTAINS(open, "wrote");
}

TEST("a manifest in a repository runs without a package directory") {
  needSandbox();
  const Package package = makePackage("pwd; ls -a /home /root /mnt; echo end");
  const std::string output = resolve(package, {}, {"FAKE_MANIFEST_DIR="});
  CHECK_CONTAINS(output, "/tmp\n");
  CHECK_CONTAINS(output, "end\n");
}

TEST("the home directory is not visible as a package") {
  needSandbox();
  Package package = makePackage("echo ran");
  package.home = package.dir;
  const std::string output = resolve(package);
  CHECK_CONTAINS(output, "a directory that must stay hidden");
  CHECK_EQ(output.find("ran\n"), std::string::npos);
}

TEST("the generated root manifest needs the sandbox") {
  const Package package = makePackage("echo ran");
  const std::string root = baseDir() + "/packages/xc-root/Package.swift";
  const Args dir = {"-clonedSourcePackagesDirPath", baseDir() + "/packages"};
  resolve(package, dir);
  util::Bytes data;
  REQUIRE(util::readFile(root, data));
  const bool checks = std::string(data.begin(), data.end())
                          .find("#if !XC_PROJECT_BUILD_SANDBOX\n#error") !=
                      std::string::npos;
#ifdef __APPLE__
  CHECK(!checks);
#else
  CHECK(checks);
#endif

  Args args = dir;
  args.push_back(DisableSandbox);
  resolve(package, args);
  REQUIRE(util::readFile(root, data));
  CHECK_EQ(std::string(data.begin(), data.end()).find("#error"),
           std::string::npos);
}

TEST("without a sandbox, Package.swift only runs if the user says so") {
#ifdef __APPLE__
  SKIP("SwiftPM has its own sandbox");
#endif
  const Package package = makePackage("echo ran");
  std::string reason;
  std::string output;

  if (platform::isSandboxAvailable(reason)) {
    if (!util::isExecutable("/usr/bin/unshare"))
      SKIP("needs unshare");

    // The limit is that of the new user namespace and those in it.
    const std::string wrapper = ut::writeScript(
        "no-namespaces",
        "exec /usr/bin/unshare -Ur /bin/sh -c 'echo 0 > "
        "/proc/sys/user/max_user_namespaces && exec \"$0\" \"$@\"' '" +
            harness::programPath() + "' \"$@\"");
    const Args env = {"PATH=" + ut::tmpDir() + "/bin:/usr/bin:/bin",
                      "HOME=" + package.home, "FAKE_PACKAGE=" + package.dir};
    REQUIRE(harness::makeFakeToolchain() == ut::tmpDir() + "/bin");
    const ut::RunResult result = harness::runProgram(
        {"-resolvePackageDependencies", "-project", "App.xcodeproj",
         "SWIFT_EXEC=" + baseDir() + "/toolchain/usr/bin/swiftc"},
        baseDir() + "/project", env, wrapper);
    CHECK(result.exitCode != 0);
    output = result.out + result.err;
  } else {
    output = resolve(package);
  }

  CHECK_CONTAINS(output, "this system has no sandbox for it");
  CHECK_CONTAINS(output, DisableSandbox);
  CHECK_EQ(output.find("ran\n"), std::string::npos);
  CHECK_CONTAINS(resolve(package, {DisableSandbox}), "ran\n");
}
