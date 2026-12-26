/***********************************************************************
 *  OSXCross tools                                                     *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see pkgbuild/COPYING.                       *
 ***********************************************************************/

#include <sys/stat.h>
#include <unistd.h>

#include <cstdlib>

#include "common/tests/harness/package-check.h"
#include "harness/run.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

// The messages are those of Apple's pkgbuild on macOS 27 where it has them.

namespace {

std::string read(const std::string &path) {
  std::string content;
  REQUIRE(ut::readFile(path, content));
  return content;
}

// A directory with a small folder to pack and a scripts folder.
struct Setup {
  Setup() {
    dir = ut::tmpDir() + "/pkgbuild";
    ut::removeAll(dir);
    root = dir + "/root";
    scripts = dir + "/scripts";
    output = dir + "/out.pkg";
    REQUIRE(ut::makeDirs(root + "/opt/tool"));
    REQUIRE(ut::writeFile(root + "/opt/tool/run", "#!/bin/sh\n"));
    REQUIRE(ut::makeSymlink("run", root + "/opt/tool/link"));
    REQUIRE(ut::writeFile(root + "/opt/.DS_Store", "x"));
    REQUIRE(ut::makeDirs(scripts));
    REQUIRE(ut::writeFile(scripts + "/preinstall", "#!/bin/sh\n"));
    REQUIRE(ut::writeFile(scripts + "/.DS_Store", ""));
  }

  // The package that was written, checked for consistency.
  harness::CheckedPackage check() const {
    const std::string bytes = read(output);
    harness::CheckedPackage package;
    CHECK_EQ(harness::checkPackage(
                 std::vector<uint8_t>(bytes.begin(), bytes.end()), "", package),
             "");
    return package;
  }

  std::string dir, root, scripts, output;
};

harness::Result run(std::vector<std::string> args) {
  return harness::runTool(args);
}

std::vector<std::string> names(const harness::CheckedPackage &package) {
  std::vector<std::string> result;

  for (const auto &entry : package.payload)
    result.push_back(entry.first);

  return result;
}

} // unnamed namespace

TEST("--root packs a folder as pkgbuild does") {
  const Setup setup;
  const harness::Result result =
      run({"--root", setup.root, "--identifier", "org.example.t",
           "--scripts", setup.scripts, setup.output});
  CHECK_EQ(result.status, 0);
  CHECK_EQ(result.err, "");
  CHECK_EQ(result.out, "pkgbuild: Adding top-level preinstall script\n"
                       "pkgbuild: Wrote package to " +
                           setup.output + "\n");

  const harness::CheckedPackage package = setup.check();
  CHECK(package.members == std::vector<std::string>(
                               {"Bom", "Payload", "Scripts", "PackageInfo"}));
  CHECK(names(package) == std::vector<std::string>(
                              {".", "./opt", "./opt/tool", "./opt/tool/link",
                               "./opt/tool/run"}));
  CHECK_EQ(package.info.identifier, "org.example.t");
  CHECK_EQ(package.info.version, "0");
  CHECK(!package.info.hasInstallLocation);
  CHECK_EQ(package.info.generatorVersion, "osxcross-tools pkgbuild");
  CHECK(package.scripts ==
        std::vector<std::string>({".", "./.DS_Store", "./preinstall"}));
  CHECK_EQ(package.payload.at("./opt/tool/run").uid, 0u);
}

TEST("options of pkgbuild change the PackageInfo, the owner and the filter") {
  const Setup setup;
  const harness::Result result = run(
      {"--root", setup.root, "--identifier=org.example.t", "--version",
       "1.2", "--install-location", "/usr/local", "--ownership", "preserve",
       "--filter", "/link$", "--quiet", setup.output});
  CHECK_EQ(result.status, 0);
  CHECK_EQ(result.out, "");
  const harness::CheckedPackage package = setup.check();
  CHECK_EQ(package.info.version, "1.2");
  CHECK_EQ(package.info.installLocation, "/usr/local");
  // A filter of one's own replaces the default ones.
  CHECK(names(package) == std::vector<std::string>(
                              {".", "./opt", "./opt/.DS_Store", "./opt/tool",
                               "./opt/tool/run"}));
  CHECK_EQ(package.payload.at("./opt/tool/run").uid,
           static_cast<uint32_t>(getuid()));
}

TEST("--nopayload makes a package of scripts, or of nothing") {
  const Setup setup;
  harness::Result result =
      run({"--nopayload", "--identifier", "org.example.t", "--scripts",
           setup.scripts, setup.output});
  CHECK_EQ(result.status, 0);
  harness::CheckedPackage package = setup.check();
  CHECK(package.members ==
        std::vector<std::string>({"Scripts", "PackageInfo"}));
  CHECK(!package.info.hasPayload);

  result = run({"--nopayload", "--root", "/nowhere", "--identifier", "a",
                setup.output});
  CHECK_EQ(result.status, 0);
  package = setup.check();
  CHECK(package.members == std::vector<std::string>({"PackageInfo"}));
}

TEST("SOURCE_DATE_EPOCH makes the package reproducible") {
  const Setup setup;
  setenv("SOURCE_DATE_EPOCH", "1000000000", 1);
  const std::vector<std::string> args = {
      "--root", setup.root, "--scripts", setup.scripts, "--identifier", "a",
      "--quiet", setup.output};
  CHECK_EQ(run(args).status, 0);
  const std::string first = read(setup.output);
  const harness::CheckedPackage package = setup.check();
  CHECK_EQ(package.payload.at("./opt/tool/run").mtime, 1000000000u);
  // The times of the files do not matter when they are later.
  REQUIRE(ut::writeFile(setup.root + "/opt/tool/run", "#!/bin/sh\n"));
  CHECK_EQ(run(args).status, 0);
  CHECK(read(setup.output) == first);
  unsetenv("SOURCE_DATE_EPOCH");
}

TEST("real \"._\" files and sockets are left out with a warning") {
  const Setup setup;
  REQUIRE(ut::writeFile(setup.root + "/opt/._tool", "x"));
  const harness::Result result =
      run({"--root", setup.root, "--identifier", "a", setup.output});
  CHECK_EQ(result.status, 0);
  CHECK_CONTAINS(result.err, "pkgbuild: warning: 'opt/._tool' is not packed");
  CHECK(setup.check().payload.count("./opt/._tool") == 0);

  REQUIRE(mkfifo((setup.root + "/pipe").c_str(), 0600) == 0);
  const harness::Result fifo =
      run({"--root", setup.root, "--identifier", "a", setup.output});
  CHECK_EQ(fifo.status, 1);
  CHECK_CONTAINS(fifo.err, "'pipe' is a FIFO or device");
}

TEST("usage errors of pkgbuild") {
  const Setup setup;
  harness::Result result = run({});
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.err, "Usage: pkgbuild");

  result = run({"--identifier", "a", setup.output, "second"});
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.err, "Usage: pkgbuild");

  result = run({"--unknown", setup.output});
  CHECK_EQ(result.err.substr(0, 41),
           "pkgbuild: unrecognized option `--unknown'");

  result = run({"--sign", "x", "--root", setup.root, setup.output});
  CHECK_EQ(result.err, "pkgbuild: error: --sign is not supported yet.\n");

  result = run({"--identifier", "a", setup.output});
  CHECK_EQ(result.err, "pkgbuild: error: One of --root or --component is "
                       "required to specify package contents.\n");

  result = run({"--root", setup.root, setup.output});
  CHECK_EQ(result.err,
           "pkgbuild: error: No package identifier specified and not exactly "
           "one component to derive it from.\n");

  result = run({"--ownership", "bad", setup.output});
  CHECK_CONTAINS(result.err, "value \"bad\" invalid for --ownership");

  result = run({"--root", setup.dir + "/none", "--identifier", "a",
                setup.output});
  CHECK_CONTAINS(result.err, "Specified root path \"" + setup.dir +
                                 "/none\" does not exist.");

  result = run({"--root", setup.root, "--identifier", "a", "--filter", "(",
                setup.output});
  CHECK_CONTAINS(result.err, "bad --filter expression \"(\".");

  CHECK(access(setup.output.c_str(), F_OK) != 0);
}

TEST("an output that cannot be used is refused") {
  const Setup setup;
  const std::vector<std::string> args = {"--root", setup.root, "--identifier",
                                         "a"};
  const auto to = [&](const std::string &output) {
    std::vector<std::string> all = args;
    all.push_back(output);
    return run(all);
  };

  CHECK_CONTAINS(to(setup.dir).err, "is a directory");
  CHECK_CONTAINS(to(setup.dir + "/no/a.pkg").err,
                 "does not exist for writing \"a.pkg\".");
  CHECK_CONTAINS(to(setup.root + "/opt/a.pkg").err,
                 "cannot be written into the packed root folder");
  REQUIRE(ut::writeFile(setup.output, "old"));
  REQUIRE(ut::makeSymlink(setup.output, setup.dir + "/link.pkg"));
  CHECK_CONTAINS(to(setup.dir + "/link.pkg").err, "is a symbolic link");
  CHECK_EQ(read(setup.output), "old");

  // A failure leaves the old package.
  REQUIRE(chmod((setup.root + "/opt/tool/run").c_str(), 0) == 0);

  if (getuid() != 0) {
    CHECK_EQ(to(setup.output).status, 1);
    CHECK_EQ(read(setup.output), "old");
  }

  REQUIRE(chmod((setup.root + "/opt/tool/run").c_str(), 0644) == 0);
  CHECK_EQ(to(setup.output).status, 0);
  setup.check();
}
