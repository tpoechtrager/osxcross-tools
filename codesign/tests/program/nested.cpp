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

// Verifying nested code in bundles with the codesign program: the
// progress lines of -vvv and the messages for nested code that fails, as
// Apple's codesign on macOS 26 prints them. Apple's codesign checks nested
// code concurrently, so its order changes from run to run; here it is
// that of the files.

#include <cstdio>

#include <unistd.h>

#include "common/base/util/file.h"
#include "common/tests/harness/macho-fixtures.h"
#include "harness/bundles.h"
#include "harness/program.h"
#include "harness/signatures.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

// App.app of makeMacApp(), signed with --deep, and its real path. The
// app of an earlier call is moved out of the way.
std::string makeSignedApp(std::string &real) {
  static int count = 0;
  const std::string old = ut::tmpDir() + "/App.app";

  if (ut::pathExists(old))
    REQUIRE(!rename(old.c_str(),
                    (old + "." + std::to_string(++count)).c_str()));

  const std::string app = harness::makeMacApp();
  REQUIRE(harness::runCodesign({"-s", "-", "--deep", app}).exitCode == 0);
  real = util::getRealPath(app);
  return app;
}

std::string lines(const std::string &shown) {
  return "--prepared:" + shown + "\n--validated:" + shown + "\n";
}

} // unnamed namespace

TEST("progress lines for nested code") {
  std::string real;
  const std::string app = makeSignedApp(real);
  const std::string valid = app + ": valid on disk\n" + app +
                            ": satisfies its Designated Requirement\n";

  // Only from -vvv on; frameworks with Versions/Current/.
  ut::RunResult result = harness::runCodesign({"-v", "-v", app});
  CHECK_EQ(result.err, valid);

  result = harness::runCodesign({"-vvv", app});
  CHECK_EQ(result.exitCode, 0);
  CHECK_EQ(result.err,
           lines(real + "/Contents/Frameworks/Lib.framework/Versions/"
                        "Current/.") +
               lines(real + "/Contents/MacOS/helper") +
               lines(real + "/Contents/PlugIns/Plugin.bundle") + valid);
}

TEST("code nested in nested code") {
  // Without --deep, only the code that the app seals itself; with it,
  // also the code that a framework seals, between the lines of the
  // framework.
  const std::string app = harness::makeMacApp();
  const std::string lib = app + "/Contents/Frameworks/Lib.framework";
  const std::string sub = lib + "/Versions/A/Frameworks/Sub.framework";
  std::string data;
  REQUIRE(ut::readFile(lib + "/Versions/A/Lib", data));
  REQUIRE(ut::writeFile(sub + "/Versions/A/Sub", data, 0755));
  harness::writeInfoPlist(sub + "/Versions/A/Resources/Info.plist",
                          "com.example.sub", "Sub");
  REQUIRE(ut::makeSymlink("A", sub + "/Versions/Current"));
  REQUIRE(harness::runCodesign({"-s", "-", "--deep", app}).exitCode == 0);
  const std::string real = util::getRealPath(app);
  const std::string shownLib =
      real + "/Contents/Frameworks/Lib.framework/Versions/Current/.";

  ut::RunResult result = harness::runCodesign({"-vvv", app});
  CHECK_CONTAINS(result.err, lines(shownLib));

  result = harness::runCodesign({"-vvv", "--deep", app});
  CHECK_EQ(result.exitCode, 0);
  CHECK_CONTAINS(result.err,
                 "--prepared:" + shownLib + "\n" +
                     lines(real + "/Contents/Frameworks/Lib.framework/"
                                  "Versions/Current/Frameworks/"
                                  "Sub.framework/Versions/Current/.") +
                     "--validated:" + shownLib + "\n");
}

TEST("--deep signs code directly in Contents/ and Versions/A/") {
  const std::string app = harness::makeMacApp();
  const std::string top = app + "/Contents/top.dylib";
  const std::string extra =
      app + "/Contents/Frameworks/Lib.framework/Versions/A/libextra.dylib";
  harness::copyMachO("arm64-dylib", "extra.dylib");
  std::string data;
  REQUIRE(ut::readFile(ut::tmpDir() + "/extra.dylib", data));
  REQUIRE(ut::writeFile(top, data, 0755));
  REQUIRE(ut::writeFile(extra, data, 0755));

  ut::RunResult result = harness::runCodesign({"-s", "-", "--deep", app});
  CHECK_EQ(result.err, "");
  REQUIRE(result.exitCode == 0);

  for (const std::string &path : {top, extra}) {
    ut::Context context(path);
    result = harness::runCodesign({"-d", "-v", path});
    CHECK_CONTAINS(result.err, "flags=0x2(adhoc)");
  }

  result = harness::runCodesign({"-v", "--deep", "--strict", app});
  CHECK_EQ(result.err, "");
  CHECK_EQ(result.exitCode, 0);
}

TEST("frameworks that share their content directory by links") {
  // Level i has two frameworks whose Versions/Current is level i + 1, so
  // 2^30 paths lead to the last one.
#ifdef __linux__
  const int levels = 30;
#else
  // macOS, FreeBSD and OpenBSD resolve at most 32 links in a path of at most
  // 1024 bytes, and each level adds a link and 40 bytes. 2^18 paths are still
  // too many to check each of them.
  const int levels = 18;
#endif
  const std::string app = harness::makeMacApp();
  const std::string contents = app + "/Contents";
  const std::string tool = harness::copyMachO("arm64-exe", "tool");
  std::string data;
  REQUIRE(ut::readFile(tool, data));
  const auto getLevel = [&](int i) {
    return i ? contents + "/Resources/L" + std::to_string(i) : contents;
  };
  const auto sign = [](const std::string &path) {
    return harness::runCodesign(
               {"-f", "-s", "-", "-r=designated => always", "--no-strict",
                path})
        .exitCode;
  };

  for (int i = 0; i <= levels; ++i) {
    if (i) {
      REQUIRE(ut::writeFile(getLevel(i) + "/tool", data, 0755));
      harness::writeInfoPlist(getLevel(i) + "/Resources/Info.plist",
                              "com.example.level", "tool");
    }

    for (const char *name : {"X", "Y"}) {
      const std::string versions = getLevel(i) + "/Frameworks/" + name +
                                   ".framework/Versions";

      if (i < levels) {
        REQUIRE(ut::makeDirs(versions));
        REQUIRE(ut::makeSymlink((i ? "../../../../L" :
                                     "../../../Resources/L") +
                                    std::to_string(i + 1),
                                versions + "/Current"));
      }
    }
  }

  for (int i = levels - 1; i >= 0; --i)
    REQUIRE(sign(getLevel(i) + "/Frameworks/X.framework") == 0);

  REQUIRE(harness::runCodesign({"-s", "-", "--deep", contents +
                                "/Frameworks/Lib.framework",
                                contents + "/PlugIns/Plugin.bundle",
                                contents + "/MacOS/helper"})
              .exitCode == 0);
  REQUIRE(sign(app) == 0);

  // --deep would sign the levels again on each path, or a level that contains
  // itself without an end.
  const std::string message =
      app + ": unsealed contents present in the root directory of an embedded "
            "framework\nIn subcomponent: " +
      contents + "/Frameworks/X.framework\n";
  CHECK_CONTAINS(harness::runCodesign({"-f", "-s", "-", "--deep", app}).err,
                 message);
  CHECK_CONTAINS(harness::runCodesign(
                     {"-f", "-s", "-", "--deep", "--no-strict", app})
                     .err,
                 message);

  // As Apple's codesign on macOS 26, which needs very long for the second
  // one.
  CHECK_EQ(harness::runCodesign({"-v", "--deep", app}).exitCode, 1);
  CHECK_EQ(harness::runCodesign({"-v", "--deep", "--no-strict", app}).exitCode,
           0);

  // The seal of the app covers this file, too; look only at the framework.
  const std::string framework = contents + "/Frameworks/X.framework";
  CHECK_EQ(harness::runCodesign({"-v", "--deep", "--no-strict", framework})
               .exitCode,
           0);
  REQUIRE(ut::writeFile(getLevel(levels) + "/Resources/added", "x"));
  CHECK_EQ(harness::runCodesign({"-v", "--deep", "--no-strict", framework})
               .exitCode,
           1);

  // A framework that contains itself.
  const std::string link =
      getLevel(2) + "/Frameworks/X.framework/Versions/Current";
  REQUIRE(unlink(link.c_str()) == 0);
  REQUIRE(ut::makeSymlink("../../../../L1", link));
  const ut::RunResult result =
      harness::runCodesign({"-v", "--deep", "--no-strict", framework});
  CHECK_EQ(result.exitCode, 1);
  CHECK_CONTAINS(result.err, ": the bundle contains itself\n");
}

TEST("every architecture of nested code must satisfy the sealed requirement") {
  const std::string app = harness::makeMacApp();
  const std::string helper = app + "/Contents/MacOS/helper";
  const std::string x86 = harness::copyMachO("x86_64-exe", "x86");
  const std::string arm = harness::copyMachO("arm64-exe", "arm");
  const std::string otherX86 = harness::copyMachO("x86_64-exe", "other-x86");
  const std::string otherArm = harness::copyMachO("arm64-exe", "other-arm");
  REQUIRE(harness::runCodesign({"-s", "-", "-i", "helper", x86, arm})
              .exitCode == 0);
  REQUIRE(harness::runCodesign({"-s", "-", "-i", "other", otherX86, otherArm})
              .exitCode == 0);
  harness::writeUniversal(helper, {x86, arm});
  REQUIRE(harness::runCodesign({"-s", "-",
                                app + "/Contents/Frameworks/Lib.framework",
                                app + "/Contents/PlugIns/Plugin.bundle", app})
              .exitCode == 0);
  REQUIRE(harness::runCodesign({"-v", "--deep", app}).exitCode == 0);

  // Each architecture in turn is replaced by validly signed code that the
  // seal does not name.
  for (const std::vector<std::string> &slices :
       {std::vector<std::string>{x86, otherArm},
        std::vector<std::string>{otherX86, arm}}) {
    harness::writeUniversal(helper, slices);
    REQUIRE(harness::runCodesign({"-v", helper}).exitCode == 0);

    for (const char *option : {"--deep", "--strict"}) {
      ut::RunResult result = harness::runCodesign({"-vv", option, app});
      CHECK_EQ(result.exitCode, 1);
      CHECK_CONTAINS(result.err,
                     app + ": nested code is modified or invalid\n");
      CHECK_EQ(result.out, "file modified: " + util::getRealPath(helper) +
                               "\n");
    }
  }
}

TEST("nested code is known by its sealed requirement, not by its CDHash") {
  // As with Apple's codesign on macOS 26.
  const std::string app = harness::makeMacApp();
  const std::string helper = app + "/Contents/MacOS/helper";
  REQUIRE(harness::runCodesign({"-s", "-", "-i", "helper",
                                "-r=designated => identifier \"helper\"",
                                helper})
              .exitCode == 0);
  REQUIRE(harness::runCodesign({"-s", "-",
                                app + "/Contents/Frameworks/Lib.framework",
                                app + "/Contents/PlugIns/Plugin.bundle", app})
              .exitCode == 0);
  const std::string shown = util::getRealPath(helper);

  // Signed again: another CDHash, the same identifier.
  REQUIRE(harness::runCodesign({"-s", "-", "-f", "-i", "helper", "-o",
                                "runtime", helper})
              .exitCode == 0);
  CHECK_EQ(harness::runCodesign({"-v", "--deep", app}).exitCode, 0);

  REQUIRE(harness::runCodesign({"-s", "-", "-f", "-i", "other", helper})
              .exitCode == 0);
  ut::RunResult result = harness::runCodesign({"-vv", app});
  CHECK_EQ(result.exitCode, 1);
  CHECK_CONTAINS(result.err, app + ": nested code is modified or invalid\n");
  CHECK_EQ(result.out, "file modified: " + shown + "\n");

  // Not code any more.
  REQUIRE(ut::writeFile(helper, "text\n"));
  result = harness::runCodesign({"-v", app});
  CHECK_EQ(result.exitCode, 1);
  CHECK_EQ(result.err, app + ": code object is not signed at all\n"
                             "In subcomponent: " + shown + "\n");
}

TEST("nested code with a requirement that cannot be read") {
  const std::string app = harness::makeMacApp();
  const std::string resources = app + "/Contents/_CodeSignature/CodeResources";
  const std::string executable = app + "/Contents/MacOS/App";
  REQUIRE(harness::runCodesign({"-s", "-", "--deep", app}).exitCode == 0);
  std::string original;
  REQUIRE(ut::readFile(resources, original));

  for (const char *requirement :
       {"<string>identifier</string>", "<string></string>", "<true/>"}) {
    std::string data = original;
    const size_t helper = data.find("<key>MacOS/helper</key>");
    REQUIRE(helper != std::string::npos);
    const std::string key = "<key>requirement</key>";
    const size_t begin = data.find(key, helper) + key.size();
    const size_t end = data.find("</string>", begin) + 9;
    data.replace(begin, end - begin, requirement);
    harness::sealResources(executable, resources, data);

    ut::RunResult result = harness::runCodesign({"-v", app});
    CHECK_EQ(result.exitCode, 1);
    CHECK_EQ(result.err,
             app + ": the sealed resource directory is invalid\n");
  }
}

TEST("nested bundles with any extension") {
  // Apple's codesign takes every directory with a dot in its name in a
  // nested place as a bundle (ResourceBuilder::scan() in
  // libsecurity_codesigning). Xcode has such plug-ins (.dvtplugin,
  // .xrplugin, .devicekitplugin); Apple's codesign on macOS 26 verifies
  // them as nested code.
  const std::string app = harness::makeMacApp();
  const std::string plugin = app + "/Contents/PlugIns/Tool.dvtplugin";
  harness::writeInfoPlist(plugin + "/Contents/Info.plist",
                          "com.example.tool", "Tool");
  const std::string fixture = harness::copyMachO("arm64-bundle");
  REQUIRE(ut::makeDirs(plugin + "/Contents/MacOS"));
  REQUIRE(!rename(fixture.c_str(), (plugin + "/Contents/MacOS/Tool").c_str()));
  REQUIRE(ut::writeFile(app + "/Contents/PlugIns/data/a.txt", "a"));
  REQUIRE(harness::runCodesign({"-s", "-", "--deep", app}).exitCode == 0);

  // Sealed with its CDHash, not file by file; a directory without a dot
  // stays a directory of files.
  const harness::BundleCheck check =
      harness::checkBundle(app + "/Contents", app + "/Contents/MacOS/App",
                           app + "/Contents/Info.plist");
  CHECK_EQ(check.errors, "");
  CHECK_CONTAINS(check.files2 + ",", ",PlugIns/Tool.dvtplugin,");
  CHECK_NOT_CONTAINS(check.files2, "PlugIns/Tool.dvtplugin/");
  CHECK_CONTAINS(check.files2 + ",", ",PlugIns/data/a.txt,");

  const std::string real = util::getRealPath(app);
  ut::RunResult result = harness::runCodesign({"-vvv", "--deep", app});
  CHECK_EQ(result.exitCode, 0);
  CHECK_CONTAINS(result.err, lines(real + "/Contents/PlugIns/Tool.dvtplugin"));
}

TEST("nested code that fails") {
  std::string real;
  std::string app = makeSignedApp(real);

  // Unsigned: the other nested code is still checked.
  REQUIRE(harness::runCodesign(
              {"--remove-signature", app + "/Contents/MacOS/helper"})
              .exitCode == 0);
  ut::RunResult result = harness::runCodesign({"-vvv", app});
  CHECK_EQ(result.exitCode, 1);
  CHECK_EQ(result.err,
           lines(real + "/Contents/Frameworks/Lib.framework/Versions/"
                        "Current/.") +
               lines(real + "/Contents/PlugIns/Plugin.bundle") + app +
               ": code object is not signed at all\nIn subcomponent: " +
               real + "/Contents/MacOS/helper\nIn architecture: x86_64\n");

  // Signed again after the app: it does not match its seal.
  app = makeSignedApp(real);
  REQUIRE(harness::runCodesign({"-f", "-s", "-", "-i", "other",
                                app + "/Contents/PlugIns/Plugin.bundle"})
              .exitCode == 0);
  result = harness::runCodesign({"-vv", app});
  CHECK_EQ(result.exitCode, 1);
  CHECK_EQ(result.err, app + ": nested code is modified or invalid\n");
  CHECK_EQ(result.out,
           "file modified: " + real + "/Contents/PlugIns/Plugin.bundle\n");

  // A changed Info.plist of a framework, also without --deep.
  app = makeSignedApp(real);
  const std::string info =
      app + "/Contents/Frameworks/Lib.framework/Versions/A/Resources/"
            "Info.plist";
  harness::writeInfoPlist(info, "com.example.changed", "Lib");
  result = harness::runCodesign({"-v", app});
  CHECK_EQ(result.exitCode, 1);
  CHECK_EQ(result.err, app + ": invalid Info.plist (plist or signature "
                             "have been modified)\nIn subcomponent: " +
                           real +
                           "/Contents/Frameworks/Lib.framework\n"
                           "In architecture: arm64\n");
}

TEST("resources of nested code with --deep") {
  std::string real;
  const std::string app = makeSignedApp(real);
  const std::string lib = real + "/Contents/Frameworks/Lib.framework";
  REQUIRE(ut::writeFile(app + "/Contents/Frameworks/Lib.framework/Versions/"
                              "A/Resources/new.txt",
                        "x"));

  // Without --deep the resources of nested code are not checked.
  CHECK_EQ(harness::runCodesign({"-v", app}).exitCode, 0);

  // The path of the file keeps Versions/Current; the framework is
  // prepared, but not validated.
  ut::RunResult result = harness::runCodesign({"-vvv", "--deep", app});
  CHECK_EQ(result.exitCode, 1);
  CHECK_CONTAINS(result.err, "--prepared:" + lib + "/Versions/Current/.\n");
  CHECK(result.err.find("--validated:" + lib) == std::string::npos);
  CHECK_CONTAINS(result.err, app + ": a sealed resource is missing or "
                                   "invalid\nIn subcomponent: " +
                                 lib + "\n");
  CHECK_EQ(result.out,
           "file added: " + lib + "/Versions/Current/Resources/new.txt\n");
}

TEST("a missing CodeResources") {
  std::string real;
  std::string app = makeSignedApp(real);
  REQUIRE(!unlink((app + "/Contents/Frameworks/Lib.framework/Versions/A/"
                         "_CodeSignature/CodeResources")
                      .c_str()));
  CHECK_EQ(harness::runCodesign({"-v", app}).exitCode, 0);

  const std::string lib = real + "/Contents/Frameworks/Lib.framework";
  ut::RunResult result = harness::runCodesign({"-vvv", "--deep", app});
  CHECK_EQ(result.exitCode, 1);
  CHECK_CONTAINS(result.err, "--prepared:" + lib + "/Versions/Current/.\n");
  CHECK_CONTAINS(result.err, app + ": invalid resource directory (directory "
                                   "or signature have been modified)\n"
                                   "In subcomponent: " +
                                 lib + "\n");

  REQUIRE(!unlink((app + "/Contents/_CodeSignature/CodeResources").c_str()));
  result = harness::runCodesign({"-v", app});
  CHECK_EQ(result.exitCode, 1);
  CHECK_EQ(result.err, app + ": invalid resource directory (directory or "
                             "signature have been modified)\n");

  // A main executable whose signature does not seal the resources.
  REQUIRE(!rename(app.c_str(), (app + ".old").c_str()));
  app = harness::makeMacApp();
  result = harness::runCodesign({"-v", app});
  CHECK_EQ(result.exitCode, 1);
  CHECK_EQ(result.err, app + ": code object is not signed at all\n"
                             "In architecture: arm64\n");
  const std::string standalone = harness::copyMachO("arm64-exe");
  REQUIRE(harness::runCodesign({"-s", "-", standalone}).exitCode == 0);
  REQUIRE(!rename(standalone.c_str(), (app + "/Contents/MacOS/App").c_str()));
  result = harness::runCodesign({"-v", app});
  CHECK_EQ(result.exitCode, 1);
  CHECK_EQ(result.err, app + ": code has no resources but signature "
                             "indicates they must be present\n");
}

TEST("-a selects an architecture of the main executable only") {
  const std::string app = harness::makeMacApp();
  // The nested code has arm64 or x86_64 only.
  REQUIRE(!rename(harness::copyMachO("universal").c_str(),
                  (app + "/Contents/MacOS/App").c_str()));
  REQUIRE(harness::runCodesign({"-s", "-", "--deep", app}).exitCode == 0);

  for (const char *arch : {"x86_64", "arm64"}) {
    ut::Context context(arch);
    CHECK_EQ(harness::runCodesign({"-v", "-a", arch, app}).err, "");
    CHECK_EQ(harness::runCodesign({"-v", "-a", arch, "--deep", app}).err, "");
  }

  CHECK_EQ(harness::runCodesign({"-v", "-a", "i386", app}).exitCode, 1);
}

// Apple's codesign on macOS 26 takes every file in these places as code.
TEST("files that are not Mach-O where nested code is must be signed") {
  for (const std::string name : {"top", "MacOS/s.sh", "Helpers/.hidden",
                                 "Frameworks/sub/x.txt",
                                 "Frameworks/Lib.framework/Versions/A/a.map"}) {
    ut::Context context(name);
    std::string real;
    const std::string app = makeSignedApp(real);
    const std::string file = app + "/Contents/" + name;
    const std::string target =
        name.compare(0, 15, "Frameworks/Lib.") == 0
            ? app + "/Contents/Frameworks/Lib.framework"
            : app;
    REQUIRE(ut::writeFile(file, "#!/bin/sh\n", 0755));

    for (const std::vector<std::string> &extra :
         {std::vector<std::string>(), std::vector<std::string>({"--no-strict"}),
          std::vector<std::string>({"--dryrun"})}) {
      std::vector<std::string> args = {"-f", "-s", "-", target};
      args.insert(args.begin(), extra.begin(), extra.end());
      const ut::RunResult result = harness::runCodesign(args);
      CHECK_EQ(result.exitCode, 1);
      CHECK_EQ(result.err,
               target + ": replacing existing signature\n" + target +
                   ": code object is not signed at all\nIn subcomponent: " +
                   util::getRealPath(file) + "\n");
    }

    // --deep seals the file by its hash.
    CHECK_EQ(harness::runCodesign({"-f", "-s", "-", "--deep", app}).exitCode,
             0);
    CHECK_EQ(harness::runCodesign({"-v", "--deep", "--strict", app}).exitCode,
             0);
  }
}

TEST("a signed script where nested code is") {
  std::string real;
  const std::string app = makeSignedApp(real);
  const std::string script = app + "/Contents/MacOS/s.sh";
  REQUIRE(ut::writeFile(script, "#!/bin/sh\n", 0755));

  if (harness::runCodesign({"-s", "-", script}).exitCode)
    SKIP("no extended attributes in the file system of the test");

  CHECK_EQ(harness::runCodesign({"-f", "-s", "-", app}).exitCode, 0);
  CHECK_EQ(harness::runCodesign({"-v", "--deep", "--strict", app}).exitCode, 0);
}

// Apple's codesign takes them as files that are not Mach-O.
TEST("objects and universal archives where nested code is") {
  const std::string archive = "!<arch>\n" + std::string(8, 'x');
  util::Bytes universal(28);
  util::writeBE32(universal.data(), 0xcafebabe);
  util::writeBE32(universal.data() + 4, 1);
  util::writeBE32(universal.data() + 8, 0x0100000c); // arm64
  util::writeBE32(universal.data() + 16, 32);
  util::writeBE32(universal.data() + 20,
                  static_cast<uint32_t>(archive.size()));
  universal.resize(32);
  const std::string files[] = {
      util::toString(harness::readMachO("arm64-object")),
      util::toString(universal) + archive};

  for (const std::string &data : files) {
    ut::Context context(data[0] == files[0][0] ? "object" : "archive");
    std::string real;
    const std::string app = makeSignedApp(real);
    const std::string file = app + "/Contents/Frameworks/extra";
    REQUIRE(ut::writeFile(file, data));

    ut::RunResult result = harness::runCodesign({"-f", "-s", "-", app});
    CHECK_EQ(result.exitCode, 1);
    CHECK_CONTAINS(result.err, "code object is not signed at all\n"
                               "In subcomponent: " + util::getRealPath(file));

    result = harness::runCodesign({"-f", "-s", "-", "--deep", app});
    CHECK_EQ(result.exitCode, 0);
    CHECK_EQ(harness::runCodesign({"-v", "--deep", "--strict", app}).exitCode,
             0);

    // Signed in its extended attributes, if the file system has them.
    if (harness::runCodesign({"-s", "-", file}).exitCode == 0)
      CHECK_EQ(harness::runCodesign({"-f", "-s", "-", app}).exitCode, 0);
  }
}
