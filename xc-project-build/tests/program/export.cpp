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

// -exportArchive with the codesign of this repository and profiles of a test
// PKI.

#include <cstdio>
#include <map>
#include <string>

#include "common/base/plist/plist.h"
#include "common/base/util/file.h"
#include "common/tests/harness/macho-fixtures.h"
#include "common/tests/harness/python.h"
#include "harness/archive.h"
#include "harness/program.h"
#include "harness/signed-archive.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

struct Fixture : harness::SignedArchive {
  explicit Fixture(bool macOS = false) : harness::SignedArchive(macOS) {}

  std::string quote; // around the keychain path

  // Writes the options with the profile for the app and the extension and
  // returns their path.
  std::string options(const std::string &method, const std::string &profile,
                      const std::string &more = std::string()) {
    const std::string file = work + "/options.plist";
    REQUIRE(ut::writeFile(
        file, "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<plist "
              "version=\"1.0\"><dict><key>method</key><string>" +
                  method +
                  "</string><key>provisioningProfiles</key><dict>"
                  "<key>org.example.a</key><string>" +
                  profile + "</string><key>org.example.a.s</key><string>" +
                  profile + "</string></dict>" + more + "</dict></plist>\n"));
    return file;
  }

  // A tool that fails when it is asked to sign without --timestamp=none, so
  // that no test asks a timestamp server.
  std::string offline(const std::string &name, const std::string &program) {
    const std::string file = work + "/" + name;
    REQUIRE(ut::writeFile(file,
                          "#!/bin/sh\n"
                          "case \" $* \" in\n"
                          "*\" --sign \"*)\n"
                          "  case \" $* \" in\n"
                          "  *\" --timestamp=none \"*) ;;\n"
                          "  *) echo 'signs with a timestamp' >&2; exit 99 ;;\n"
                          "  esac ;;\n"
                          "esac\n"
                          "exec '" +
                              program + "' \"$@\"\n",
                          0755));
    return file;
  }

  ut::RunResult run(const std::vector<std::string> &args) {
    std::vector<std::string> all = {"-exportArchive", "-archivePath", path,
                                    "-provisioningProfilePath", profiles,
                                    "OTHER_CODE_SIGN_FLAGS=--keychain " +
                                        quote + keys + quote +
                                        " --timestamp=none"};
    all.insert(all.end(), args.begin(), args.end());
    return harness::runProgram(
        all, ut::tmpDir(),
        {"CODESIGN=" + offline("codesign", UT_CODESIGN), "PATH=/usr/bin:/bin",
         "PRODUCTBUILD=" + offline("productbuild", UT_PRODUCTBUILD),
         "XB_TEST_PROFILE_ROOT=" + pki + "/root.der",
         "SOURCE_DATE_EPOCH=1798329906"});
  }
};

plist::Value readPlist(const std::string &path) {
  std::string text;
  REQUIRE(ut::readFile(path, text));
  plist::Value value;
  REQUIRE(plist::parse(text, value));
  return value;
}

} // unnamed namespace

TEST("-exportArchive writes an .ipa and its property lists") {
  harness::requirePython();
  Fixture f;
  const std::string out = ut::tmpDir() + "/out";
  const std::string manifest =
      "<key>manifest</key><dict><key>appURL</key><string>https://e/a.ipa"
      "</string><key>displayImageURL</key><string>https://e/57.png</string>"
      "<key>fullSizeImageURL</key><string>https://e/512.png</string></dict>";
  const std::vector<std::string> args = {
      "-exportPath", out, "-exportOptionsPlist",
      f.options("release-testing", "adhoc", manifest)};
  ut::RunResult result = f.run(args);

  if (result.exitCode != 0)
    FAIL(result.out + result.err);

  CHECK_CONTAINS(result.out, "Exported A to: " + out + "\n");
  CHECK_CONTAINS(result.out, "** EXPORT SUCCEEDED **");

  std::vector<std::string> names;
  REQUIRE(util::listDirectory(out, names));
  CHECK(names == std::vector<std::string>(
                     {"A.ipa", "DistributionSummary.plist",
                      "ExportOptions.plist", "manifest.plist"}));

  harness::runPython(
      "import stat, zipfile\n"
      "z = zipfile.ZipFile('out/A.ipa')\n"
      "assert z.testzip() is None\n"
      "n = z.namelist()\n"
      "assert n[:2] == ['Payload/', 'Payload/A.app/'], n\n"
      "assert z.getinfo('Payload/A.app/A').external_attr >> 16 == "
      "stat.S_IFREG | 0o755\n"
      "for p in ['Payload/A.app/', 'Payload/A.app/PlugIns/S.appex/']:\n"
      "    assert z.read(p + 'embedded.mobileprovision') == "
      "open('profiles/adhoc.mobileprovision', 'rb').read()\n"
      "assert 'Payload/A.app/Frameworks/F.framework/_CodeSignature/"
      "CodeResources' in n\n");

  const plist::Value summary = readPlist(out + "/DistributionSummary.plist");
  const plist::Value &app = summary["A.ipa"][0];
  CHECK_EQ(app["name"].string, "A.app");
  CHECK_EQ(app["team"]["id"].string, "TEAM123456");
  CHECK_EQ(app["profile"]["name"].string, "adhoc");
  CHECK_EQ(app["embeddedBinaries"][0]["name"].string, "S.appex");
  const plist::Value used = readPlist(out + "/ExportOptions.plist");
  CHECK_EQ(used["method"].string, "release-testing");
  CHECK_EQ(used["teamID"].string, "TEAM123456");
  CHECK_EQ(used["provisioningProfiles"]["org.example.a"].string, "adhoc");
  const plist::Value items = readPlist(out + "/manifest.plist")["items"];
  CHECK_EQ(items[0]["metadata"]["platform-identifier"].string,
           "com.apple.platform.iphoneos");

  // Again into the same directory.
  result = f.run(args);
  CHECK_EQ(result.exitCode, 0);
  CHECK(util::listDirectory(out, names));
  CHECK_EQ(names.size(), 4u);
}

TEST("a failed export leaves the export path as it was") {
  Fixture f;
  const std::string out = ut::tmpDir() + "/out";
  REQUIRE(ut::makeDirs(out));
  REQUIRE(ut::writeFile(out + "/A.ipa", "old"));
  ut::RunResult result = f.run(
      {"-exportPath", out, "-exportOptionsPlist",
       f.options("release-testing", "store")});
  CHECK_EQ(result.exitCode, 65);
  CHECK_CONTAINS(result.err, "error: exportArchive No \"iOS Ad Hoc\"");
  CHECK_CONTAINS(result.out, "** EXPORT FAILED **");
  std::vector<std::string> names;
  REQUIRE(util::listDirectory(out, names));
  CHECK(names == std::vector<std::string>(1, "A.ipa"));
  std::string old;
  CHECK(ut::readFile(out + "/A.ipa", old) && old == "old");

  // A directory in the way of an output file.
  REQUIRE(ut::makeDirs(out + "/ExportOptions.plist"));
  result = f.run({"-exportPath", out, "-exportOptionsPlist",
                  f.options("release-testing", "adhoc")});
  CHECK_EQ(result.exitCode, 65);
  CHECK_CONTAINS(result.err, "is in the way");
  CHECK(ut::readFile(out + "/A.ipa", old) && old == "old");
  REQUIRE(util::listDirectory(out, names));
  CHECK_EQ(names.size(), 2u);

  result = f.run({"-exportPath", f.path + "/out", "-exportOptionsPlist",
                  f.options("release-testing", "adhoc")});
  CHECK_CONTAINS(result.err, "the export path and the archive overlap");
}

TEST("the command line of -exportArchive") {
  Fixture f;
  ut::RunResult result =
      harness::runProgram({"-exportArchive", "-archivePath", "a"});
  CHECK_EQ(result.exitCode, 64);
  CHECK_CONTAINS(result.err, "The flag -exportOptionsPlist is required when "
                             "specifying -exportArchive.");
  result = harness::runProgram(
      {"-exportArchive", "-archivePath", "a", "-exportOptionsPlist", "o"});
  CHECK_CONTAINS(result.err, "The flag -exportPath is required when "
                             "specifying -exportArchive. Distribution driver "
                             "requires destination path.");
  result = f.run({"-exportPath", "out", "-exportOptionsPlist",
                  f.work + "/none.plist"});
  CHECK_EQ(result.exitCode, 70);
  CHECK_CONTAINS(result.err, "error: Couldn't load -exportOptionsPlist");
  result = f.run({"-exportPath", "out", "-exportOptionsPlist",
                  f.options("developer-id", "adhoc")});
  CHECK_EQ(result.exitCode, 70);
  CHECK_CONTAINS(result.err, "expected one {app-store-connect");
}

TEST("-exportArchive writes a macOS app signed with Developer ID") {
  Fixture f(true);
  const std::string out = ut::tmpDir() + "/out";
  const std::string options = f.work + "/options.plist";
  REQUIRE(ut::writeFile(options, "<plist version=\"1.0\"><dict>"
                                 "<key>method</key><string>developer-id"
                                 "</string></dict></plist>\n"));
  const std::vector<std::string> args = {"-exportPath", out,
                                         "-exportOptionsPlist", options};
  ut::RunResult result = f.run(args);

  if (result.exitCode != 0)
    FAIL(result.out + result.err);

  CHECK_CONTAINS(result.err, "was not signed with the hardened runtime");
  std::vector<std::string> names;
  REQUIRE(util::listDirectory(out, names));
  CHECK(names == std::vector<std::string>(
                     {"A.app", "DistributionSummary.plist",
                      "ExportOptions.plist"}));
  CHECK(!util::pathExists(out + "/A.app/Contents/embedded.provisionprofile"));
  const plist::Value summary = readPlist(out + "/DistributionSummary.plist");
  CHECK_EQ(summary["A.app"][0]["certificate"]["type"].string,
           "Developer ID Application");

  // Again: the app is replaced.
  result = f.run(args);
  CHECK_EQ(result.exitCode, 0);
}

TEST("-exportArchive writes a package for the Mac App Store") {
  harness::requirePython();
  Fixture f(true);
  const std::string out = ut::tmpDir() + "/out";
  const std::string options = f.work + "/options.plist";
  const auto write = [&](const std::string &more) {
    REQUIRE(ut::writeFile(
        options, "<plist version=\"1.0\"><dict><key>method</key><string>"
                 "app-store-connect</string><key>provisioningProfiles</key>"
                 "<dict><key>org.example.a</key><string>store</string></dict>" +
                     more + "</dict></plist>\n"));
  };
  write(std::string());
  const std::vector<std::string> args = {"-exportPath", out,
                                         "-exportOptionsPlist", options};
  ut::RunResult result = f.run(args);

  if (result.exitCode != 0)
    FAIL(result.out + result.err);

  std::vector<std::string> names;
  REQUIRE(util::listDirectory(out, names));
  CHECK(names == std::vector<std::string>(
                     {"A.pkg", "DistributionSummary.plist",
                      "ExportOptions.plist"}));
  // A xar archive whose table of contents has a signature.
  harness::runPython(
      "import struct, zlib\n"
      "d = open('out/A.pkg', 'rb').read()\n"
      "magic, header, version, size = struct.unpack('>4sHHQ', d[:16])\n"
      "assert magic == b'xar!'\n"
      "toc = zlib.decompress(d[header:header + size])\n"
      "assert b'<signature' in toc and b'X509Certificate' in toc\n");
  const plist::Value summary = readPlist(out + "/DistributionSummary.plist");
  CHECK_EQ(summary["A.pkg"][0]["profile"]["name"].string, "store");

  write("<key>installerSigningCertificate</key><string>no such name</string>");
  result = f.run(args);
  CHECK_EQ(result.exitCode, 65);
  CHECK_CONTAINS(result.err, "no such name");
}

TEST("-exportArchive writes only the app for mac-application") {
  Fixture f(true);
  const std::string out = ut::tmpDir() + "/out";
  const std::string options = f.work + "/options.plist";
  REQUIRE(ut::writeFile(
      options, "<plist version=\"1.0\"><dict><key>method</key><string>"
               "mac-application</string><key>signingCertificate</key>"
               "<string>-</string></dict></plist>\n"));
  ut::RunResult result =
      f.run({"-exportPath", out, "-exportOptionsPlist", options});

  if (result.exitCode != 0)
    FAIL(result.out + result.err);

  std::vector<std::string> names;
  REQUIRE(util::listDirectory(out, names));
  CHECK(names == std::vector<std::string>(1, "A.app"));
}

TEST("-exportArchive checks the kind of the certificates") {
  Fixture f(true);
  const std::string out = ut::tmpDir() + "/out";
  const std::string options = f.work + "/options.plist";
  const auto runWith = [&](const std::string &plist) {
    REQUIRE(ut::writeFile(options, "<plist version=\"1.0\"><dict>" + plist +
                                       "</dict></plist>\n"));
    return f.run({"-exportPath", out, "-exportOptionsPlist", options});
  };
  ut::RunResult result = runWith(
      "<key>method</key><string>developer-id</string>"
      "<key>signingCertificate</key><string>Apple Development</string>");
  CHECK_EQ(result.exitCode, 65);
  CHECK_CONTAINS(result.err, "is not of the kind that the method");

  // The usage of an installer certificate, not its name, decides.
  std::string identity;
  REQUIRE(ut::readFile(f.pki + "/odd-installer-identity.pem", identity));
  REQUIRE(ut::writeFile(f.keys + "/odd-installer.pem", identity, 0600));
  result = runWith(
      "<key>method</key><string>app-store-connect</string>"
      "<key>provisioningProfiles</key><dict><key>org.example.a</key>"
      "<string>store</string></dict><key>installerSigningCertificate</key>"
      "<string>Test Org Installer</string>");
  CHECK_EQ(result.exitCode, 65);
  CHECK_CONTAINS(result.err, "is not an installer certificate");
}

TEST("-exportArchive takes quoted keychain paths") {
  Fixture f;
  const std::string keys = ut::tmpDir() + "/signing keys";
  REQUIRE(rename(f.keys.c_str(), keys.c_str()) == 0);
  f.keys = keys;
  f.quote = "\"";
  const ut::RunResult result =
      f.run({"-exportPath", ut::tmpDir() + "/out", "-exportOptionsPlist",
             f.options("release-testing", "adhoc")});

  if (result.exitCode != 0)
    FAIL(result.out + result.err);
}

namespace {

const char *const ParentKey =
    "com.apple.developer.parent-application-identifiers";
const char *const ClipsKey =
    "com.apple.developer.associated-appclip-app-identifiers";

// The fixture with the App Clip AppClips/C.app, signed with these values of
// the two entitlements that pair them; an empty value leaves one out.
struct ClipFixture : Fixture {
  ClipFixture(const std::string &parent, const std::string &clips) {
    const std::string clip = app() + "/AppClips/C.app";
    harness::writeBundle(clip, "org.example.a.Clip", "arm64-ios");
    sign(clip, withEntry("org.example.a.Clip", ParentKey, parent));
    sign(app(), withEntry("org.example.a", ClipsKey, clips));
  }

  std::string withEntry(const std::string &bundleID, const char *key,
                        const std::string &entry) {
    const std::string file = writeEntitlements(bundleID);
    plist::Value value = readPlist(file);

    if (!entry.empty()) {
      plist::Value entries = plist::makeArray();
      entries.append(plist::makeString(entry));
      value.set(key, entries);
    }

    REQUIRE(ut::writeFile(file, plist::writeXML(value)));
    return file;
  }

  // Exports with ad hoc profiles that authorize these values.
  ut::RunResult exportClip(const std::string &parent,
                           const std::string &clips) {
    addProfile("clip", "org.example.a.Clip", "distribution",
               {"--device", "0001", "--entitlement",
                std::string(ParentKey) + "=" + parent + ","});
    addProfile("app", "org.example.a", "distribution",
               {"--device", "0001", "--entitlement",
                std::string(ClipsKey) + "=" + clips + ","});
    const std::string file = work + "/options.plist";
    REQUIRE(ut::writeFile(
        file, "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<plist "
              "version=\"1.0\"><dict><key>method</key><string>release-testing"
              "</string><key>provisioningProfiles</key><dict>"
              "<key>org.example.a</key><string>app</string>"
              "<key>org.example.a.s</key><string>adhoc</string>"
              "<key>org.example.a.Clip</key><string>clip</string>"
              "</dict></dict></plist>\n"));
    return run({"-exportPath", ut::tmpDir() + "/out", "-exportOptionsPlist",
                file});
  }
};

const char *const AppID = "TEAM123456.org.example.a";
const char *const ClipID = "TEAM123456.org.example.a.Clip";

} // unnamed namespace

TEST("-exportArchive signs an app with an App Clip") {
  harness::requirePython();
  ClipFixture f(AppID, ClipID);
  const ut::RunResult result = f.exportClip(AppID, ClipID);

  if (result.exitCode != 0)
    FAIL(result.out + result.err);

  harness::runPython(
      "import zipfile\n"
      "n = zipfile.ZipFile('out/A.ipa').namelist()\n"
      "p = 'Payload/A.app/AppClips/C.app/'\n"
      "assert p + 'embedded.mobileprovision' in n, n\n"
      "assert p + '_CodeSignature/CodeResources' in n, n\n");
}

TEST("-exportArchive checks the pair of an app and its App Clip") {
  harness::requirePython();
  const auto expect = [](const std::string &parent, const std::string &clips,
                         const std::string &profileParent,
                         const std::string &error) {
    ClipFixture f(parent, clips);
    const ut::RunResult result = f.exportClip(profileParent, ClipID);
    CHECK_EQ(result.exitCode, 65);
    CHECK_CONTAINS(result.err, error);
    CHECK(!ut::pathExists(ut::tmpDir() + "/out/A.ipa"));
    REQUIRE(util::removeTree(ut::tmpDir()));
    REQUIRE(ut::makeDirs(ut::tmpDir()));
  };

  expect(AppID, "", AppID,
         std::string("A.app: the entitlement ") + ClipsKey +
             " must have exactly one entry");
  expect(AppID, ClipID, "TEAM123456.*",
         std::string("doesn't match the entitlements file's value for the ") +
             ParentKey);
  expect("TEAM123456.org.example.other", ClipID,
         "TEAM123456.org.example.other",
         std::string("C.app: the ") + ParentKey +
             " entitlement does not name TEAM123456.org.example.a");
}

TEST("-exportArchive signs an app with a watch app") {
  harness::requirePython();
  Fixture f;
  const std::string watch = f.app() + "/Watch/W.app";
  const char *const id = "org.example.a.watchkitapp";
  harness::writeBundle(watch, id, "arm64_32-exe");
  f.sign(watch, f.writeEntitlements(id));
  // The app is signed again for its new resources.
  f.sign(f.app(), f.writeEntitlements("org.example.a"));
  f.addProfile("app", "org.example.a", "distribution", {"--device", "0001"});
  f.addProfile("watch", id, "distribution", {"--device", "0002"});

  const std::string file = f.work + "/options.plist";
  REQUIRE(ut::writeFile(
      file, "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<plist "
            "version=\"1.0\"><dict><key>method</key><string>release-testing"
            "</string><key>provisioningProfiles</key><dict>"
            "<key>org.example.a</key><string>app</string>"
            "<key>org.example.a.s</key><string>adhoc</string>"
            "<key>org.example.a.watchkitapp</key><string>watch</string>"
            "</dict></dict></plist>\n"));
  const ut::RunResult result =
      f.run({"-exportPath", ut::tmpDir() + "/out", "-exportOptionsPlist",
             file});

  if (result.exitCode != 0)
    FAIL(result.out + result.err);

  harness::runPython(
      "import zipfile\n"
      "n = zipfile.ZipFile('out/A.ipa').namelist()\n"
      "p = 'Payload/A.app/Watch/W.app/'\n"
      "assert p + 'embedded.mobileprovision' in n, n\n"
      "assert p + '_CodeSignature/CodeResources' in n, n\n");
}

TEST("-exportArchive keeps the program in _WatchKitStub and, for the App "
     "Store, writes WatchKitSupport2 and MessagesApplicationSupport") {
  harness::requirePython();
  Fixture f;
  const std::string watch = f.app() + "/Watch/W.app";
  const char *const id = "org.example.a.watchkitapp";
  harness::writeBundle(watch, id, "arm64_32-exe");
  const std::string program =
      util::toString(harness::readMachO("arm64_32-exe"));
  REQUIRE(ut::writeFile(watch + "/_WatchKitStub/WK", program, 0755));
  REQUIRE(ut::writeFile(f.path + "/WatchKitSupport2/WK", program, 0755));
  REQUIRE(ut::writeFile(f.path + "/MessagesApplicationSupport/"
                                 "MessagesApplicationStub",
                        program, 0755));
  f.sign(watch, f.writeEntitlements(id));
  f.sign(f.app(), f.writeEntitlements("org.example.a"));
  f.addProfile("app", "org.example.a", "distribution", {});
  f.addProfile("watch", id, "distribution", {});
  f.addProfile("extension", "org.example.a.s", "distribution", {});

  const std::string file = f.work + "/options.plist";
  REQUIRE(ut::writeFile(
      file, "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<plist "
            "version=\"1.0\"><dict><key>method</key><string>app-store-connect"
            "</string><key>provisioningProfiles</key><dict>"
            "<key>org.example.a</key><string>app</string>"
            "<key>org.example.a.s</key><string>extension</string>"
            "<key>org.example.a.watchkitapp</key><string>watch</string>"
            "</dict></dict></plist>\n"));
  const ut::RunResult result =
      f.run({"-exportPath", ut::tmpDir() + "/out", "-exportOptionsPlist",
             file});

  if (result.exitCode != 0)
    FAIL(result.out + result.err);

  harness::runPython(
      "import zipfile\n"
      "z = zipfile.ZipFile('out/A.ipa')\n"
      "assert z.read('MessagesApplicationSupport/MessagesApplicationStub')\n"
      "p = 'Payload/A.app/Watch/W.app/'\n"
      "s = open('A.xcarchive/WatchKitSupport2/WK', 'rb').read()\n"
      "assert z.read(p + '_WatchKitStub/WK') == s\n"
      "assert z.read('WatchKitSupport2/WK') == s\n");
}
