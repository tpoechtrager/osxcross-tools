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

// Bundles without a main executable through the command line, compared
// with what Apple's codesign on macOS 26 wrote and printed for the same
// bundles.

#include <unistd.h>

#include "common/base/util/bytes.h"
#include "common/base/util/file.h"
#include "common/crypto/crypto.h"
#include "harness/bundles.h"
#include "common/tests/harness/certificates.h"
#include "harness/program.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

std::string infoPlist(const std::string &identifier) {
  return "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
         "<plist version=\"1.0\">\n<dict>\n" +
         (identifier.empty()
              ? std::string()
              : "\t<key>CFBundleIdentifier</key>\n\t<string>" + identifier +
                    "</string>\n") +
         "\t<key>CFBundlePackageType</key>\n\t<string>BNDL</string>\n"
         "</dict>\n</plist>\n";
}

// ut::tmpDir()/<name>: Contents/Info.plist, Resources/file.txt and
// Resources/en.lproj/L.strings, as in the measurements.
std::string makeResourceBundle(const std::string &name = "Res.bundle",
                               const std::string &identifier =
                                   "com.example.res") {
  const std::string path = ut::tmpDir() + "/" + name;
  REQUIRE(ut::writeFile(path + "/Contents/Info.plist", infoPlist(identifier)));
  REQUIRE(ut::writeFile(path + "/Contents/Resources/file.txt", "data\n"));
  REQUIRE(ut::writeFile(path + "/Contents/Resources/en.lproj/L.strings",
                        "\"a\"=\"b\";\n"));
  return path;
}

std::string sha256Of(const std::string &path) {
  std::string content;

  if (!ut::readFile(path, content))
    return "missing";

  return util::toHex(crypto::hash(crypto::SHA256, util::toBytes(content)));
}

} // unnamed namespace

TEST("a bundle without a main executable") {
  const std::string path = makeResourceBundle();
  const std::string signature = path + "/Contents/_CodeSignature/";
  ut::RunResult result = harness::runCodesign({"-s", "-", "-v", path});
  CHECK_EQ(result.exitCode, 0);
  CHECK_EQ(result.err, path + ": signed bundle [com.example.res]\n");

  // The SHA-256 of the files that Apple's codesign wrote: the SHA-1
  // CodeDirectory, the SHA-256 one as CodeRequirements-1 and an empty
  // CodeSignature.
  CHECK_EQ(sha256Of(signature + "CodeDirectory"),
           "5957ac8bf09230af58a0a735104a367bfa98d072763968b5cfb96647ef664c53");
  CHECK_EQ(sha256Of(signature + "CodeRequirements"),
           "987920904eab650e75788c054aa0b0524e6a80bfc71aa32df8d237a61743f986");
  CHECK_EQ(sha256Of(signature + "CodeRequirements-1"),
           "e51d499b955d56766dadc940017f25b712056b78f754088cbb21ea480a1c6bd4");
  CHECK_EQ(sha256Of(signature + "CodeResources"),
           "5191dc3075cb8767469578f2f5200ce0a88ed7e1a66e905e470d82210bf6a420");
  CHECK_EQ(sha256Of(signature + "CodeSignature"),
           "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");

  // The lines of Apple's codesign.
  result = harness::runCodesign({"-dvvvv", path});
  CHECK_EQ(result.exitCode, 0);
  CHECK_EQ(result.err,
           "Executable=" + util::getRealPath(path) + "/Contents/Info.plist\n"
           "Identifier=com.example.res\n"
           "Format=bundle\n"
           "CodeDirectory v=20100 size=192 flags=0x2(adhoc) hashes=1+3 "
           "location=embedded\n"
           "Hash type=sha256 size=32\n"
           "CandidateCDHash sha1=f0aaccd09b32009eb5cc819a74355c9941fbe86a\n"
           "CandidateCDHashFull sha1="
           "f0aaccd09b32009eb5cc819a74355c9941fbe86a\n"
           "CandidateCDHash sha256=e51d499b955d56766dadc940017f25b712056b78\n"
           "CandidateCDHashFull sha256=e51d499b955d56766dadc940017f25b712056b"
           "78f754088cbb21ea480a1c6bd4\n"
           "Hash choices=sha1,sha256\n"
           "CMSDigest=5957ac8bf09230af58a0a735104a367bfa98d072763968b5cfb96647"
           "ef664c53\n"
           "CMSDigestType=2\n"
           "Page size=none\n"
           "CDHash=e51d499b955d56766dadc940017f25b712056b78\n"
           "Signature=adhoc\n"
           "Info.plist entries=2\n"
           "TeamIdentifier=not set\n"
           "Sealed Resources version=2 rules=13 files=2\n"
           "Internal requirements count=0 size=12\n");

  result = harness::runCodesign({"-d", "-r-", path});
  CHECK_EQ(result.out,
           "# designated => cdhash "
           "H\"f0aaccd09b32009eb5cc819a74355c9941fbe86a\" or "
           "cdhash H\"e51d499b955d56766dadc940017f25b712056b78\"\n");

  result = harness::runCodesign({"-v", "--strict", "-v", path});
  CHECK_EQ(result.exitCode, 0);
  CHECK_EQ(result.err, path + ": valid on disk\n" + path +
                           ": satisfies its Designated Requirement\n");

  result = harness::runCodesign({"-s", "-", path});
  CHECK_EQ(result.exitCode, 1);
  CHECK_EQ(result.err, path + ": is already signed\n");

  // Signing again with SHA-256 alone removes CodeRequirements-1.
  result = harness::runCodesign(
      {"-f", "-s", "-", "--digest-algorithm=sha256", path});
  CHECK_EQ(result.err, path + ": replacing existing signature\n");
  CHECK(!ut::pathExists(signature + "CodeRequirements-1"));
  CHECK_EQ(harness::runCodesign({"-v", path}).exitCode, 0);

  // Apple's codesign removes the files and keeps the directory, also when
  // there is no signature.
  result = harness::runCodesign({"--remove-signature", path});
  CHECK_EQ(result.exitCode, 0);
  CHECK(!ut::pathExists(signature + "CodeDirectory"));
  CHECK(!ut::pathExists(signature + "CodeResources"));
  CHECK(ut::pathExists(signature));
  CHECK_EQ(harness::runCodesign({"--remove-signature", path}).exitCode, 0);

  result = harness::runCodesign({"-v", path});
  CHECK_EQ(result.exitCode, 1);
  CHECK_EQ(result.err, path + ": code object is not signed at all\n");
  result = harness::runCodesign({"-dv", path});
  CHECK_EQ(result.err, path + ": code object is not signed at all\n");
}

TEST("changes to a bundle without a main executable") {
  // The messages of Apple's codesign on macOS 26.
  const std::string path = makeResourceBundle();
  REQUIRE(harness::runCodesign({"-s", "-", path}).exitCode == 0);
  REQUIRE(ut::writeFile(path + "/Contents/Resources/file.txt", "changed\n"));
  ut::RunResult result = harness::runCodesign({"-v", path});
  CHECK_EQ(result.exitCode, 1);
  CHECK_EQ(result.err, path + ": a sealed resource is missing or invalid\n"
                              "file modified: " +
                           util::getRealPath(path) +
                           "/Contents/Resources/file.txt\n");

  REQUIRE(ut::writeFile(path + "/Contents/Info.plist",
                        infoPlist("com.example.res") + "<!-- x -->\n"));
  result = harness::runCodesign({"-v", path});
  CHECK_EQ(result.exitCode, 1);
  CHECK_EQ(result.err, path + ": invalid Info.plist (plist or signature "
                              "have been modified)\n");
  CHECK_CONTAINS(harness::runCodesign({"-dv", path}).err,
                 "\nInfo.plist=not bound\n");
}

TEST("identifiers of bundles without a main executable") {
  // Without CFBundleIdentifier, the name of the bundle and, ad hoc, the
  // SHA-1 of the Info.plist.
  const std::string path = makeResourceBundle("noid.bundle", "");
  REQUIRE(harness::runCodesign({"-s", "-", path}).exitCode == 0);
  const std::string sha1 = util::toHex(
      crypto::hash(crypto::SHA1, util::toBytes(infoPlist(""))));
  CHECK_CONTAINS(harness::runCodesign({"-dv", path}).err,
                 "\nIdentifier=noid-" + sha1 + "\n");

  // A CFBundleExecutable that does not exist counts as none.
  const std::string missing = makeResourceBundle("Missing.bundle");
  harness::writeInfoPlist(missing + "/Contents/Info.plist",
                          "com.example.missing", "Missing");
  ut::RunResult result = harness::runCodesign({"-s", "-", "-v", missing});
  CHECK_EQ(result.exitCode, 0);
  CHECK_EQ(result.err, missing + ": signed bundle [com.example.missing]\n");
  CHECK(ut::pathExists(missing + "/Contents/_CodeSignature/CodeDirectory"));
}

TEST("bundles without a main executable in an app") {
  // As in macOS apps that keep resource bundles in PlugIns/: --deep signs
  // them, and without it the app cannot be signed.
  const std::string app = harness::makeMacApp();
  ut::RunResult result = harness::runCodesign({"-s", "-", "--deep", app});
  REQUIRE(result.exitCode == 0);

  const std::string inner = app + "/Contents/PlugIns/Res.bundle";
  REQUIRE(ut::writeFile(inner + "/Contents/Info.plist",
                        infoPlist("com.example.res")));
  REQUIRE(ut::writeFile(inner + "/Contents/Resources/file.txt", "data\n"));
  result = harness::runCodesign({"-f", "-s", "-", app});
  CHECK_EQ(result.exitCode, 1);
  CHECK_CONTAINS(result.err, "code object is not signed at all\n"
                             "In subcomponent: ");
  CHECK_CONTAINS(result.err, "/Contents/PlugIns/Res.bundle\n");

  result = harness::runCodesign({"-f", "-s", "-", "--deep", app});
  CHECK_EQ(result.exitCode, 0);
  CHECK(ut::pathExists(inner + "/Contents/_CodeSignature/CodeDirectory"));
  CHECK_EQ(harness::runCodesign({"-v", "--deep", app}).exitCode, 0);

  REQUIRE(ut::writeFile(inner + "/Contents/Resources/file.txt", "x"));
  result = harness::runCodesign({"-v", "--deep", app});
  CHECK_EQ(result.exitCode, 1);
}

TEST("a bundle without a main executable with a certificate") {
  const harness::TestPKI pki = harness::makeTestPKI();
  const std::string path = makeResourceBundle();
  ut::RunResult result = harness::runCodesign({"-s", pki.identityPEM, path});
  REQUIRE(result.exitCode == 0);
  std::string cms;
  REQUIRE(ut::readFile(path + "/Contents/_CodeSignature/CodeSignature", cms));
  // The CMS signature without a blob header, as Apple's codesign writes
  // it.
  CHECK(cms.size() > 1000);
  CHECK_EQ(cms[0], '\x30');

  result = harness::runCodesign({"-vv", path});
  CHECK_EQ(result.exitCode, 0);
  result = harness::runCodesign({"-dvv", path});
  CHECK_CONTAINS(result.err,
                 "Authority=Developer ID Application: Test (TEAM123456)\n");
  result = harness::runCodesign({"-d", "-r-", path});
  CHECK_CONTAINS(result.out, "designated => identifier \"com.example.res\" ");

  cms[cms.size() - 1] ^= 1;
  REQUIRE(ut::writeFile(path + "/Contents/_CodeSignature/CodeSignature", cms));
  CHECK_EQ(harness::runCodesign({"-v", path}).exitCode, 1);
}

TEST("requirements that do not match the signature") {
  // Apple's codesign checks them before -d -r- shows them.
  const std::string path = makeResourceBundle();
  REQUIRE(harness::runCodesign({"-s", "-", path}).exitCode == 0);
  REQUIRE(!unlink((path + "/Contents/_CodeSignature/CodeRequirements")
                      .c_str()));

  const ut::RunResult result = harness::runCodesign({"-d", "-r-", path});
  CHECK_EQ(result.exitCode, 1);
  CHECK_CONTAINS(result.err, path + ": invalid signature (code or signature "
                                    "have been modified)\n");
  CHECK_EQ(result.out, "");
}

namespace {

// A static archive with one member, as ar(1) writes it.
std::string staticArchive(const std::string &member) {
  std::string header = "a.o/            0           0     0     644     ";
  const std::string size = std::to_string(member.size());
  header += size + std::string(10 - size.size(), ' ') + "`\n";
  return "!<arch>\n" + header + member;
}

// A fat file with two static archives, as lipo(1) writes it.
std::string fatArchive() {
  const std::string arm64 = staticArchive("arm64 object\n");
  const std::string x8664 = staticArchive("x86_64 object\n");
  util::Bytes header(0x4000, 0);
  util::writeBE32(&header[0], 0xcafebabe);
  util::writeBE32(&header[4], 2);
  const uint32_t archs[2][4] = {
      {0x0100000c, 0, 0x4000, uint32_t(arm64.size())},
      {0x01000007, 3, 0x8000, uint32_t(x8664.size())}};

  for (size_t i = 0; i < 2; ++i) {
    for (size_t j = 0; j < 4; ++j)
      util::writeBE32(&header[8 + i * 20 + j * 4], archs[i][j]);

    util::writeBE32(&header[8 + i * 20 + 16], 14);
  }

  std::string data(header.begin(), header.end());
  data += arm64 + std::string(0x4000 - arm64.size(), '\0') + x8664;
  return data;
}

} // unnamed namespace

TEST("a bundle whose main executable is a static archive") {
  // Apple's codesign on macOS 26 signs a static framework like a bundle
  // without a main executable, with the archive as the code. It leaves
  // the archive unchanged; for a fat archive of arm64 and x86_64 objects,
  // its files in _CodeSignature/ were the same as ours.
  for (const std::string &archive : {staticArchive("object\n"), fatArchive()}) {
    const std::string path = makeResourceBundle("Static.bundle");
    const std::string executable = path + "/Contents/MacOS/Static";
    harness::writeInfoPlist(path + "/Contents/Info.plist",
                            "com.example.static", "Static");
    REQUIRE(ut::writeFile(executable, archive));

    ut::RunResult result = harness::runCodesign({"-s", "-", "-v", path});
    CHECK_EQ(result.exitCode, 0);
    CHECK_EQ(result.err,
             path + ": signed bundle with generic [com.example.static]\n");
    std::string content;
    CHECK(ut::readFile(executable, content) && content == archive);
    CHECK(ut::pathExists(path + "/Contents/_CodeSignature/CodeDirectory"));

    result = harness::runCodesign({"-d", "-vvv", path});
    CHECK_EQ(result.exitCode, 0);
    CHECK_CONTAINS(result.err, "\nFormat=bundle with generic\n");
    CHECK_CONTAINS(result.err, "flags=0x2(adhoc) hashes=1+3 location=embedded");
    CHECK_CONTAINS(result.err, "\nHash choices=sha1,sha256\n");
    CHECK_EQ(harness::runCodesign({"-v", "--strict", path}).exitCode, 0);

    result = harness::runCodesign({"-s", "-", path});
    CHECK_EQ(result.exitCode, 1);
    CHECK_EQ(result.err, path + ": is already signed\n");

    REQUIRE(ut::writeFile(executable, archive + "\n"));
    CHECK_EQ(harness::runCodesign({"-v", path}).exitCode, 1);

    REQUIRE(harness::runCodesign({"--remove-signature", path}).exitCode == 0);
    CHECK(!ut::pathExists(path + "/Contents/_CodeSignature"
                                 "/CodeDirectory"));
    CHECK_EQ(harness::runCodesign({"-v", path}).err,
             path + ": code object is not signed at all\n");
    ut::removeAll(path);
  }
}
