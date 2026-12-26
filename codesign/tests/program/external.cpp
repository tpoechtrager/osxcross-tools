/***********************************************************************
 *  OSXCross codesign                                                  *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see codesign/COPYING.                       *
 ***********************************************************************/

#include <csignal>

#include <sys/resource.h>
#include <sys/stat.h>
#include <unistd.h>

#include "common/base/macho/file.h"
#include "common/base/macho/macho.h"
#include "common/base/util/bytes.h"
#include "common/crypto/crypto.h"
#include "harness/bundles.h"
#include "common/tests/harness/certificates.h"
#include "common/tests/harness/macho-fixtures.h"
#include "harness/program.h"
#include "test-framework/files.h"
#include "test-framework/process.h"
#include "test-framework/test.h"

TEST("a detached signature leaves a read-only executable unchanged") {
  const std::string path = harness::copyMachO("x86_64-exe");
  const std::string sig = path + ".sig";
  std::string original, after;
  REQUIRE(ut::readFile(path, original));
  REQUIRE(chmod(path.c_str(), 0444) == 0);
  REQUIRE(harness::runCodesign({"-s", "-", "-D", sig, path}).exitCode == 0);
  REQUIRE(ut::readFile(path, after));
  CHECK_EQ(original, after);
  CHECK_EQ(harness::runCodesign({"--detached", sig, "-v", path}).exitCode, 0);
  CHECK_EQ(harness::runCodesign({"-v", path}).exitCode, 1);
  REQUIRE(chmod(path.c_str(), 0644) == 0);
  after.back() ^= 1;
  REQUIRE(ut::writeFile(path, after));
  CHECK_EQ(harness::runCodesign({"-D", sig, "-v", path}).exitCode, 1);
}

TEST("a detached signature must not overwrite its input through an alias") {
  const std::string path = harness::copyMachO("arm64-exe");
  const std::string alias = path + ".link";
  std::string original, after;
  REQUIRE(ut::readFile(path, original));
  REQUIRE(symlink(path.c_str(), alias.c_str()) == 0);
  CHECK(harness::runCodesign({"-s", "-", "-D", alias, path}).exitCode != 0);
  CHECK(harness::runCodesign({"-s", "-", "-D", path, path}).exitCode != 0);
  REQUIRE(ut::readFile(path, after));
  CHECK_EQ(original, after);
}

TEST("a write error leaves an existing detached signature") {
  const std::string path = harness::copyMachO("arm64-exe");
  const std::string sig = ut::tmpDir() + "/sig";
  std::string before, after;
  REQUIRE(harness::runCodesign({"-s", "-", "-D", sig, path}).exitCode == 0);
  REQUIRE(ut::readFile(sig, before));
  REQUIRE(!chmod(sig.c_str(), 0600));

  EXPECT_EXIT(0, "") {
    struct rlimit limit = {64, 64};
    signal(SIGXFSZ, SIG_IGN);
    REQUIRE(!setrlimit(RLIMIT_FSIZE, &limit));
    CHECK_EQ(harness::runCodesign({"-s", "-", "-i", "other", "-D", sig, path})
                 .exitCode,
             1);
  };
  REQUIRE(ut::readFile(sig, after));
  CHECK(before == after);

  // It is replaced through a link, and keeps its mode.
  struct stat st;
  REQUIRE(ut::makeSymlink("sig", ut::tmpDir() + "/link"));
  REQUIRE(harness::runCodesign({"-s", "-", "-i", "other", "-D",
                                ut::tmpDir() + "/link", path})
              .exitCode == 0);
  REQUIRE(ut::readFile(sig, after));
  CHECK(before != after);
  REQUIRE(!stat(sig.c_str(), &st));
  CHECK_EQ(st.st_mode & 0777, 0600u);

  // Something else than a file is written to.
  CHECK_EQ(harness::runCodesign({"-s", "-", "-D", "/dev/null", path}).exitCode,
           0);
  REQUIRE(!stat("/dev/null", &st));
  CHECK(S_ISCHR(st.st_mode));
}

TEST("a bad detached signature cannot fall back to the embedded signature") {
  const std::string path = harness::copyMachO("x86_64-exe");
  const std::string sig = path + ".sig";
  REQUIRE(harness::runCodesign({"-s", "-", path}).exitCode == 0);
  REQUIRE(ut::writeFile(sig, "bad signature"));
  CHECK(harness::runCodesign({"-v", "-D", sig, path}).exitCode != 0);
  CHECK_EQ(harness::runCodesign({"-v", path}).exitCode, 0);
}

TEST("detached files match the output of Apple's codesign on macOS 27.3") {
  // SHA-256 of the entire output of codesign -s - -i probe -D sig file
  // on 26C91. The empty file uses the default identifier.
  const std::string note = ut::tmpDir() + "/note";
  const std::string empty = ut::tmpDir() + "/empty";
  REQUIRE(ut::writeFile(note, "hello\n"));
  REQUIRE(ut::writeFile(empty, ""));
  const struct {
    std::string path;
    const char *sha256;
  } cases[] = {
      {note,
       "9175302e9d1380147729df8a5bdb6a1a9a3c7e5d0d88f8419b8414a42ce2419f"},
      {empty,
       "60db4de9cf84b9f4ca67f9f5771c0d478e73a1670afb9524c411e089305c3e8d"},
      {harness::copyMachO("x86_64-exe"),
       "0c8a454ee4c281aaeb74697633f715b1f489d212876283a137e07101d67f207c"},
      {harness::copyMachO("arm64-exe"),
       "0c7d1245a237177bbd36cfd35f3034bd2d76bde944b4d0fbc9418aae2eb3ec33"},
      {harness::copyMachO("universal"),
       "5494a6b45a9a7b3ecc5a90c22feed875b4a8ec85cbec66958c06127bcf19541d"},
      {harness::copyDiskImage("small.dmg"),
       "9ef8e237b861fbb6569527f866c883e55f3009da488a32e9d2e6e639ff08b3d8"},
  };

  for (const auto &c : cases) {
    ut::Context context(c.path);
    const std::string sig = c.path + ".sig";
    std::vector<std::string> args = {"-s", "-", "-D", sig};

    if (c.path != empty)
      args.insert(args.end(), {"-i", "probe"});

    args.push_back(c.path);
    REQUIRE(harness::runCodesign(args).exitCode == 0);
    std::string data;
    REQUIRE(ut::readFile(sig, data));
    CHECK_EQ(util::toHex(crypto::hash(crypto::SHA256, util::toBytes(data))),
             c.sha256);
    CHECK_EQ(harness::runCodesign({"-vv", "-D", sig, c.path}).exitCode, 0);
    const auto display = harness::runCodesign({"-dv", "-D", sig, c.path});
    CHECK_CONTAINS(display.err, "location=explicit detached");
    data.resize(data.size() - 1);
    REQUIRE(ut::writeFile(sig, data));
    CHECK_EQ(harness::runCodesign({"-v", "-D", sig, c.path}).exitCode, 1);
  }
}

TEST("the external identifier is used for display and requirements") {
  const std::string path = harness::copyMachO("universal");
  const std::string sig = path + ".sig";
  REQUIRE(harness::runCodesign({"-s", "-", "-i", "inside", path})
              .exitCode == 0);
  std::string before, after;
  REQUIRE(ut::readFile(path, before));
  REQUIRE(harness::runCodesign(
              {"-s", "-", "-i", "outside", "--detached=" + sig, path})
              .exitCode == 0);
  REQUIRE(ut::readFile(path, after));
  CHECK_EQ(before, after);
  CHECK_CONTAINS(harness::runCodesign({"-dv", path}).err, "Identifier=inside");
  CHECK_CONTAINS(harness::runCodesign({"-dv", "-D", sig, path}).err,
                 "Identifier=outside");
  CHECK_EQ(harness::runCodesign({"-v", "-D", sig, "-R=identifier outside",
                                 path}).exitCode, 0);
  CHECK_EQ(harness::runCodesign({"-v", "-D", sig, "-R=identifier inside",
                                 path}).exitCode, 3);
  CHECK_EQ(harness::runCodesign({"-v", "-D", sig, "-a", "arm64", path})
               .exitCode, 0);
}

TEST("a detached bundle signature carries CodeResources") {
  for (const std::string name : {"Example.app", "Example.bundle"}) {
    const std::string path = ut::tmpDir() + "/" + name;
    const std::string sig = path + ".sig";
    const std::string base = path + "/Contents/";
    const std::string file = base + "Resources/a.txt";
    harness::writeInfoPlist(base + "Info.plist", "org.example.App", "App");

    if (name == "Example.app")
      harness::copyMachO("arm64-exe", name + "/Contents/MacOS/App");

    REQUIRE(ut::writeFile(file, "original"));
    REQUIRE(harness::runCodesign({"-s", "-", "-D", sig, path}).exitCode == 0);
    CHECK(!ut::pathExists(base + "_CodeSignature"));
    CHECK_CONTAINS(harness::runCodesign({"-dvv", "-D", sig, path}).err,
                   "Sealed Resources version=2");
    CHECK_EQ(harness::runCodesign({"-v", "-D", sig, path}).exitCode, 0);
    REQUIRE(ut::writeFile(file, "changed"));
    CHECK_EQ(harness::runCodesign({"-v", "-D", sig, path}).exitCode, 1);
    CHECK(harness::runCodesign({"-s", "-", "-D", file, path}).exitCode != 0);
  }
}

TEST("a detached signature with a certificate covers the plain file") {
  const auto pki = harness::makeTestPKI();
  const std::string path = ut::tmpDir() + "/script";
  const std::string sig = path + ".sig";
  REQUIRE(ut::writeFile(path, "#!/bin/sh\nexit 0\n"));
  REQUIRE(harness::runCodesign({"-s", pki.identityPEM, "-D", sig, path})
              .exitCode == 0);
  CHECK_EQ(harness::runCodesign({"-vv", "-D", sig, path}).exitCode, 0);
  REQUIRE(ut::writeFile(path, "#!/bin/sh\nexit 1\n"));
  CHECK_EQ(harness::runCodesign({"-v", "-D", sig, path}).exitCode, 1);
}

TEST("a detached bundle signature uses existing nested signatures") {
  const std::string path = harness::makeMacApp();
  const std::string sig = path + ".sig";
  const std::string helper = path + "/Contents/MacOS/helper";
  REQUIRE(harness::runCodesign({"-s", "-", "--deep", path}).exitCode == 0);
  std::string before, after;
  REQUIRE(ut::readFile(helper, before));
  REQUIRE(harness::runCodesign({"-s", "-", "--deep", "-D", sig, path})
              .exitCode == 0);
  CHECK_EQ(harness::runCodesign({"-v", "--deep", "-D", sig, path}).exitCode,
           0);
  REQUIRE(ut::readFile(helper, after));
  CHECK_EQ(before, after);
  CHECK_EQ(harness::runCodesign({"-v", "--deep", path}).exitCode, 0);
}

// Apple's codesign on macOS 27.3 signs such files, but its file holds only
// one of the two signatures and it rejects it for the other variant.
TEST("the CPU type index cannot distinguish arm64 from arm64e") {
  const std::string path = harness::copyMachO("universal3");
  const std::string sig = path + ".sig";
  const auto result = harness::runCodesign({"-s", "-", "-D", sig, path});
  CHECK_EQ(result.exitCode, 1);
  CHECK_CONTAINS(result.err, "duplicate CPU type");
  CHECK(!ut::pathExists(sig));
}

TEST("the CPU type index cannot distinguish x86_64 from x86_64h") {
  macho::Container container;
  container.fat = true;
  container.slices.resize(2);
  container.slices[0].cpuType = container.slices[1].cpuType =
      macho::CPUTypeX8664;
  container.slices[0].cpuSubtype = macho::CPUSubtypeX86All;
  container.slices[1].cpuSubtype = macho::CPUSubtypeX8664H;
  const std::string path = ut::tmpDir() + "/fat";
  const std::string sig = path + ".sig";
  REQUIRE(ut::writeFile(
      path, util::toString(macho::assemble(
                container, {harness::readMachO("x86_64-exe"),
                            harness::readMachO("x86_64h-exe")}))));
  const auto result = harness::runCodesign({"-s", "-", "-D", sig, path});
  CHECK_EQ(result.exitCode, 1);
  CHECK_CONTAINS(result.err, "duplicate CPU type");
  CHECK(!ut::pathExists(sig));
}

TEST("a detached signature covers every page of an archive") {
  const std::string path = ut::tmpDir() + "/lib.a";
  const std::string sig = path + ".sig";
  std::string contents = "!<arch>\n" + std::string(8192, 'x');
  REQUIRE(ut::writeFile(path, contents));
  REQUIRE(harness::runCodesign({"-s", "-", "-P", "4096", "-D", sig, path})
              .exitCode == 0);
  CHECK_CONTAINS(harness::runCodesign({"-dv", "-D", sig, path}).err,
                 "hashes=3+2 location=explicit detached");
  CHECK_EQ(harness::runCodesign({"-v", "-D", sig, path}).exitCode, 0);
  contents.back() ^= 1;
  REQUIRE(ut::writeFile(path, contents));
  CHECK_EQ(harness::runCodesign({"-v", "-D", sig, path}).exitCode, 1);
}

TEST("a detached signature cannot name the same CPU twice") {
  const std::string path = harness::copyMachO("universal");
  const std::string sig = path + ".sig";
  REQUIRE(harness::runCodesign({"-s", "-", "-D", sig, path}).exitCode == 0);
  std::string data;
  REQUIRE(ut::readFile(sig, data));
  // macOS 26 writes the shared entry at 12 and CPU entries at 20 and 28.
  REQUIRE(data.size() >= 36);
  data.replace(28, 4, data.substr(20, 4));
  REQUIRE(ut::writeFile(sig, data));
  const auto display = harness::runCodesign({"-d", "-D", sig, path});
  CHECK_EQ(display.exitCode, 1);
  CHECK_CONTAINS(display.err, "invalid or unsupported format for signature");
  CHECK_EQ(harness::runCodesign({"-v", "-D", sig, path}).exitCode, 1);
}
