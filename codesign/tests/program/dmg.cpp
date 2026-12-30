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

// Signing, verifying and displaying disk images with the codesign program,
// compared with what Apple's codesign on macOS 26 wrote and printed for
// the same images.

#include "common/base/util/bytes.h"
#include "common/codesign/blob/blob.h"
#include "common/crypto/crypto.h"
#include "common/tests/harness/certificates.h"
#include "harness/csverify.h"
#include "harness/encrypted-image.h"
#include "harness/program.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

std::string sha256Of(const std::string &path) {
  std::string content;
  REQUIRE(ut::readFile(path, content));
  return util::toHex(crypto::hash(crypto::SHA256, util::toBytes(content)));
}

// Puts a signature that holds nothing but the entries into the unsigned image
// 'path', as "stapler staple" does with the ticket of the notary service.
void addSignature(const std::string &path,
                  const std::vector<blob::Entry> &entries) {
  std::string content;
  REQUIRE(ut::readFile(path, content));
  util::Bytes data = util::toBytes(content);
  util::Bytes trailer(data.end() - 512, data.end());
  data.resize(data.size() - 512);
  const util::Bytes signature =
      blob::makeSuperBlob(blob::MagicEmbeddedSignature, entries);
  util::writeBE64(trailer.data() + 296, data.size());
  util::writeBE64(trailer.data() + 304, signature.size());
  util::append(data, signature);
  util::append(data, trailer);
  REQUIRE(ut::writeFile(path, util::toString(data)));
}

blob::Entry ticketEntry(const std::string &content = "s8ch a ticket") {
  blob::Entry entry;
  entry.type = 0x10002;
  entry.payload =
      blob::make(blob::MagicBlobWrapper, util::toBytes(content));
  return entry;
}

} // unnamed namespace

TEST("disk images signed as Apple's codesign signs them") {
  // The SHA-256 of the files that Apple's codesign on macOS 26 wrote for
  // these images and commands. The names go into the identifiers.
  struct Case {
    const char *image, *as;
    std::vector<std::string> args;
    const char *sha256;
  } cases[] = {
      {"small.dmg", "small-adhoc.dmg", {"-s", "-"},
       "bad77bab6a4b2f711e6fc6c613fd6c9766b133d26d698ac874180255070a27c5"},
      {"mid.dmg", "mid-adhoc.dmg", {"-s", "-"},
       "a9866812ede44c06bce3129971368e7a794e98b1b35996eee431139a2f4f7f55"},
      {"small.dmg", "small-sha1.dmg",
       {"-s", "-", "--digest-algorithm=sha1,sha256"},
       "7a721665f27691961345df45b2bc06f3b63387866b128870bffa920d42f22d3b"},
  };

  for (const Case &c : cases) {
    ut::Context context(c.as);
    const std::string path = harness::copyDiskImage(c.image, c.as);
    std::vector<std::string> args = c.args;
    args.push_back(path);
    const ut::RunResult result = harness::runCodesign(args);
    CHECK_EQ(result.exitCode, 0);
    CHECK_EQ(result.err, c.args.size() > 2
                             ? "warning: signing with SHA1 will be deprecated "
                               "soon. Please remove `sha1` from the "
                               "`--digest-algorithm=sha1` code signing flag.\n"
                             : "");
    CHECK_EQ(sha256Of(path), c.sha256);
    CHECK(harness::checkSignature(path).isValid());
  }
}

TEST("sign a disk image again") {
  const std::string path =
      harness::copyDiskImage("small.dmg", "small-adhoc.dmg");
  // Apple's codesign on macOS 26 reports the format and the identifier of
  // the image before it signs it.
  ut::RunResult result = harness::runCodesign({"-s", "-", "-v", path});
  CHECK_EQ(result.exitCode, 0);
  CHECK_EQ(result.err, path + ": signed  []\n");

  result = harness::runCodesign({"-s", "-", path});
  CHECK_EQ(result.exitCode, 1);
  CHECK_EQ(result.err, path + ": is already signed\n");

  // Apple's codesign on macOS 26 wrote this file for -f -i.
  result = harness::runCodesign(
      {"-f", "-s", "-", "-i", "com.example.again", "-v", path});
  CHECK_EQ(result.exitCode, 0);
  CHECK_EQ(result.err,
           path + ": replacing existing signature\n" + path +
               ": signed disk image [small-adhoc-"
               "7be6fe9026f1656f3a726b0d02cb918f8e22b70c]\n");
  CHECK_EQ(sha256Of(path),
           "83aebd05e07e36ea5e4e365cff388e891884a0c022489430d443a63f0bb1a023");
}

TEST("damaged disk images") {
  const std::string path = harness::copyDiskImage("small.dmg");
  std::string data;
  REQUIRE(ut::readFile(path, data));
  // A length of a signature that ends before the trailer.
  data[data.size() - 512 + 311] = 8;
  REQUIRE(ut::writeFile(path, data));

  const ut::RunResult result = harness::runCodesign({"-s", "-", path});
  CHECK_EQ(result.exitCode, 1);
  CHECK_EQ(result.err, path + ": disk image format unrecognized, invalid, "
                              "or unsuitable\n");
}

TEST("display and verify a signed disk image") {
  const std::string path =
      harness::copyDiskImage("small.dmg", "small-adhoc.dmg");
  REQUIRE(harness::runCodesign({"-s", "-", path}).exitCode == 0);

  // The lines of Apple's codesign on macOS 26 for the same file.
  ut::RunResult result = harness::runCodesign({"-dvvvv", path});
  CHECK_EQ(result.exitCode, 0);
  CHECK_EQ(result.err.substr(result.err.find('\n') + 1),
           "Identifier=small-adhoc-7be6fe9026f1656f3a726b0d02cb918f8e22b70c\n"
           "Format=disk image\n"
           "CodeDirectory v=20100 size=325 flags=0x2(adhoc) hashes=1+6 "
           "location=embedded\n"
           "Hash type=sha256 size=32\n"
           "CandidateCDHash sha256=a6f69991c2be8c26684a7bfa6640a995efbbfc9b\n"
           "CandidateCDHashFull sha256=a6f69991c2be8c26684a7bfa6640a995efbbfc"
           "9b5f69b47fa151296de4be7d5b\n"
           "Hash choices=sha256\n"
           "CMSDigest=a6f69991c2be8c26684a7bfa6640a995efbbfc9b5f69b47fa151296"
           "de4be7d5b\n"
           "CMSDigestType=2\n"
           "Page size=none\n"
           "CDHash=a6f69991c2be8c26684a7bfa6640a995efbbfc9b\n"
           "Signature=adhoc\n"
           "Info.plist=not bound\n"
           "TeamIdentifier=not set\n"
           "Sealed Resources=none\n"
           "Internal requirements count=0 size=12\n"
           "Total signatures=1\n"
           "Chosen signature=1\n");
  CHECK_CONTAINS(result.err, "Executable=");

  result = harness::runCodesign({"-d", "-r-", path});
  CHECK_EQ(result.out,
           "# designated => cdhash H\"a6f69991c2be8c26684a7bfa6640a995efbbfc9b"
           "\"\n");

  result = harness::runCodesign({"-v", "--strict", "-v", path});
  CHECK_EQ(result.exitCode, 0);
  CHECK_EQ(result.err, path + ": valid on disk\n" + path +
                           ": satisfies its Designated Requirement\n");

  result = harness::runCodesign({"-v", "-R=identifier x", path});
  CHECK_EQ(result.exitCode, 3);
  CHECK_EQ(result.err, "test-requirement: code failed to satisfy specified "
                       "code requirement(s)\n");

  // Apple's codesign cannot remove it.
  result = harness::runCodesign({"--remove-signature", path});
  CHECK_EQ(result.exitCode, 1);
  CHECK_EQ(result.err, path + ": operation inapplicable or not supported "
                              "for this type of code\n");
  CHECK_EQ(harness::runCodesign({"-v", path}).exitCode, 0);
}

TEST("changed and unsigned disk images") {
  // The messages of Apple's codesign on macOS 26.
  const std::string path = harness::copyDiskImage("small.dmg");
  ut::RunResult result = harness::runCodesign({"-v", path});
  CHECK_EQ(result.exitCode, 1);
  CHECK_EQ(result.err, path + ": code object is not signed at all\n");

  result = harness::runCodesign({"-dv", path});
  CHECK_EQ(result.exitCode, 1);
  CHECK_EQ(result.err, path + ": code object is not signed at all\n");

  REQUIRE(harness::runCodesign({"-s", "-", path}).exitCode == 0);
  std::string data;
  REQUIRE(ut::readFile(path, data));
  data[100] ^= 1;
  REQUIRE(ut::writeFile(path, data));
  result = harness::runCodesign({"-v", path});
  CHECK_EQ(result.exitCode, 1);
  CHECK_EQ(result.err, path + ": invalid signature (code or signature have "
                              "been modified)\n");
}

TEST("disk images with a certificate") {
  const harness::TestPKI pki = harness::makeTestPKI();
  const std::string path = harness::copyDiskImage("mid.dmg", "image.dmg");
  ut::RunResult result =
      harness::runCodesign({"-s", pki.identityPEM, path});
  REQUIRE(result.exitCode == 0);

  const harness::SignatureCheck check = harness::checkSignature(path);
  CHECK(check.isValid());
  // No suffix for signatures with a certificate.
  CHECK_EQ(check.get("0.cd0.identifier"), "image");
  CHECK_EQ(check.get("0.cd0.flags"), "0");

  result = harness::runCodesign({"-v", "-v", path});
  CHECK_EQ(result.exitCode, 0);
  CHECK_EQ(result.err, path + ": valid on disk\n" + path +
                           ": satisfies its Designated Requirement\n");

  result = harness::runCodesign({"-dvv", path});
  CHECK_CONTAINS(result.err, "Format=disk image\n");
  CHECK_CONTAINS(result.err,
                 "Authority=Developer ID Application: Test (TEAM123456)\n");

  result = harness::runCodesign({"-d", "-r-", path});
  CHECK_CONTAINS(result.out,
                 "designated => identifier image and certificate root = ");

  std::string data;
  REQUIRE(ut::readFile(path, data));
  data[data.size() - 600] ^= 1;
  REQUIRE(ut::writeFile(path, data));
  CHECK_EQ(harness::runCodesign({"-v", path}).exitCode, 1);
}

TEST("encrypted disk images signed as Apple's codesign signs them") {
  // The SHA-256 of the files that Apple's codesign on macOS 27 wrote for
  // these images and commands. The names go into the identifiers.
  struct Case {
    const char *image, *as;
    std::vector<std::string> args;
    const char *sha256;
  } cases[] = {
      {"encrypted.dmg", "encrypted-adhoc.dmg", {"-s", "-"},
       "7cbf14c2132b58ee26b60cd262a2269da274336a885a313313f84d9bc8666898"},
      {"two.dmg", "two-adhoc.dmg", {"-s", "-"},
       "2fe3cb9cf6faffcd5287e3bb3e6d0a9d580542cd8724ccfe8070e4fa79443412"},
      {"encrypted.dmg", "encrypted-sha1.dmg",
       {"-s", "-", "--digest-algorithm=sha1,sha256"},
       "10722085955e375019c17f9b8bb73eac7f059d802d12f1632b02184278f47dd9"},
      {"encrypted.dmg", "encrypted-removed.dmg", {"--remove-signature"},
       "6b630dc595f797d906618117424e27148474497f488ab5c61dcfdb9f808fdb41"},
  };

  for (const Case &c : cases) {
    ut::Context context(c.as);
    const std::string path = harness::copyDiskImage(c.image, c.as);
    std::vector<std::string> args = c.args;
    args.push_back(path);
    CHECK_EQ(harness::runCodesign(args).exitCode, 0);
    CHECK_EQ(sha256Of(path), c.sha256);
  }

  const std::string path =
      harness::copyDiskImage("encrypted.dmg", "encrypted-det.dmg");
  const std::string detached = ut::tmpDir() + "/det.sig";
  CHECK_EQ(harness::runCodesign({"-s", "-", "--detached", detached, path})
               .exitCode,
           0);
  CHECK_EQ(sha256Of(detached),
           "049cbdb9c24d114758fad7ba78ce866e43c15ce7ab1edf9a8285001b6861757c");
  CHECK_EQ(harness::runCodesign({"-v", "--detached", detached, path}).exitCode,
           0);
}

TEST("sign, show, check and remove an encrypted disk image") {
  const std::string path =
      harness::copyDiskImage("encrypted.dmg", "encrypted-adhoc.dmg");
  ut::RunResult result = harness::runCodesign({"-v", path});
  CHECK_EQ(result.exitCode, 1);
  CHECK_EQ(result.err, path + ": code object is not signed at all\n");

  // Apple's codesign on macOS 27 reports the new signature.
  const std::string identifier =
      "encrypted-adhoc-"
      "cbe812f17e8efaa3650afe8ae14c933e1ddc6bf8000cd7f6bc3e1ef4945435b0";
  result = harness::runCodesign({"-s", "-", "-v", path});
  CHECK_EQ(result.exitCode, 0);
  CHECK_EQ(result.err,
           path + ": signed encrypted disk image [" + identifier + "]\n");

  // Its lines for -dvvvv.
  result = harness::runCodesign({"-dvvvv", path});
  CHECK_EQ(result.exitCode, 0);
  CHECK_EQ(result.err.substr(result.err.find('\n') + 1),
           "Identifier=" + identifier +
               "\n"
               "Format=encrypted disk image\n"
               "CodeDirectory v=20100 size=353 flags=0x2(adhoc) hashes=1+6 "
               "location=embedded\n"
               "Hash type=sha256 size=32\n"
               "CandidateCDHash "
               "sha256=f76df77458ab7925d0248741b1ec91ce5d3ac6de\n"
               "CandidateCDHashFull sha256=f76df77458ab7925d0248741b1ec91ce5d3a"
               "c6deeffadafd00f51b46c70aca9f\n"
               "Hash choices=sha256\n"
               "CMSDigest=f76df77458ab7925d0248741b1ec91ce5d3ac6deeffadafd00f51"
               "b46c70aca9f\n"
               "CMSDigestType=2\n"
               "Page size=none\n"
               "CDHash=f76df77458ab7925d0248741b1ec91ce5d3ac6de\n"
               "Signature=adhoc\n"
               "Info.plist=not bound\n"
               "TeamIdentifier=not set\n"
               "Sealed Resources=none\n"
               "Internal requirements count=0 size=12\n"
               "Total signatures=1\n"
               "Chosen signature=1\n");

  result = harness::runCodesign({"-v", "--strict", "-v", path});
  CHECK_EQ(result.err, path + ": valid on disk\n" + path +
                           ": satisfies its Designated Requirement\n");

  result = harness::runCodesign({"-s", "-", path});
  CHECK_EQ(result.exitCode, 1);
  CHECK_EQ(result.err, path + ": is already signed\n");

  // --dryrun leaves the file.
  const std::string before = sha256Of(path);
  result = harness::runCodesign(
      {"--dryrun", "-f", "-s", "-", "-i", "other", path});
  CHECK_EQ(result.exitCode, 0);
  CHECK_EQ(harness::runCodesign({"--dryrun", "--remove-signature", path})
               .exitCode,
           0);
  CHECK_EQ(sha256Of(path), before);

  result = harness::runCodesign(
      {"-f", "-s", "-", "-i", "com.example.again", "-v", path});
  CHECK_EQ(result.err,
           path + ": replacing existing signature\n" + path +
               ": signed encrypted disk image [com.example.again]\n");
  CHECK_EQ(sha256Of(path),
           "e7c16ae9f1243396d19336455528fdc77a43d1a96b9fcfd3e50031f4357fb45e");

  result = harness::runCodesign({"--remove-signature", path});
  CHECK_EQ(result.exitCode, 0);
  result = harness::runCodesign({"-v", path});
  CHECK_EQ(result.err, path + ": code object is not signed at all\n");

  // Without -f, and the same file as for the unsigned image.
  CHECK_EQ(harness::runCodesign({"-s", "-", path}).exitCode, 0);
  CHECK_EQ(sha256Of(path),
           "7cbf14c2132b58ee26b60cd262a2269da274336a885a313313f84d9bc8666898");
}

TEST("an encrypted disk image with a certificate") {
  const harness::TestPKI pki = harness::makeTestPKI();
  // The free space of an image of hdiutil.
  const std::string path = ut::tmpDir() + "/image.dmg";
  REQUIRE(ut::writeFile(path, util::toString(harness::makeEncryptedImage(
                                  5000, 122368, {{2, 564}, {1, 616}}))));
  REQUIRE(harness::runCodesign({"-s", pki.identityPEM, path}).exitCode == 0);

  const ut::RunResult result = harness::runCodesign({"-dvv", path});
  CHECK_CONTAINS(result.err, "Identifier=image\n");
  CHECK_CONTAINS(result.err, "Format=encrypted disk image\n");
  CHECK_CONTAINS(result.err, "Authority=");
}

TEST("an encrypted disk image without room for the signature") {
  const std::string path = ut::tmpDir() + "/x.dmg";
  const std::string content =
      util::toString(harness::makeEncryptedImage(100, 300));
  REQUIRE(ut::writeFile(path, content));

  for (const std::vector<std::string> &args :
       {std::vector<std::string>{"-s", "-", path},
        std::vector<std::string>{"--dryrun", "-s", "-", path}}) {
    const ut::RunResult result = harness::runCodesign(args);
    CHECK_EQ(result.exitCode, 1);
    CHECK_EQ(result.err, path + ": the signature does not fit in front of the "
                                "data of the encrypted image\n");
  }

  std::string after;
  REQUIRE(ut::readFile(path, after));
  CHECK_EQ(after, content);
}

TEST("a damaged encrypted disk image") {
  const std::string path = harness::copyDiskImage("encrypted.dmg");
  std::string data;
  REQUIRE(ut::readFile(path, data));
  // The key blob starts in the header.
  data[87] = 8;
  REQUIRE(ut::writeFile(path, data));

  for (const char *action : {"-v", "-d", "--remove-signature"}) {
    ut::Context context(action);
    const ut::RunResult result = harness::runCodesign({action, path});
    CHECK_EQ(result.exitCode, 1);
    CHECK_EQ(result.err, path + ": disk image format unrecognized, invalid, "
                                "or unsuitable\n");
  }
}

TEST("an image with only a ticket is not signed") {
  const std::string path = harness::copyDiskImage("small.dmg", "t.dmg");
  addSignature(path, {ticketEntry()});
  const std::string stapled = sha256Of(path);
  const std::string notSigned =
      path + ": code object is not signed at all\n";

  for (const std::string &option : {"--verify", "-dv"}) {
    ut::Context context(option);
    const ut::RunResult result = harness::runCodesign({option, path});
    CHECK_EQ(result.exitCode, 1);
    CHECK_EQ(result.err, notSigned);
  }

  // As Apple's codesign on macOS 27: the signature of a UDIF image cannot be
  // removed, and signing drops the ticket.
  ut::RunResult result = harness::runCodesign({"--remove-signature", path});
  CHECK_EQ(result.exitCode, 1);
  CHECK_EQ(result.err, path + ": operation inapplicable or not supported for "
                              "this type of code\n");
  CHECK_EQ(sha256Of(path), stapled);

  result = harness::runCodesign({"-s", "-", "-v", path});
  CHECK_EQ(result.exitCode, 0);
  CHECK_EQ(result.err, path + ": signed  []\n");
  CHECK(harness::checkSignature(path).isValid());
  std::string content;
  REQUIRE(ut::readFile(path, content));
  CHECK(content.find("s8ch a ticket") == std::string::npos);
}

TEST("only a well-formed ticket makes a signature unsigned") {
  // Other entries, a second one, or another content keep the image "signed"
  // with a broken signature, which -s does not replace without -f.
  blob::Entry other = ticketEntry();
  other.type = 0x10000;
  const struct {
    const char *name;
    std::vector<blob::Entry> entries;
  } cases[] = {
      {"not a ticket", {ticketEntry("abcd")}},
      {"two tickets", {ticketEntry(), ticketEntry()}},
      {"another entry", {other}},
  };

  for (const auto &entry : cases) {
    ut::Context context(entry.name);
    const std::string path = harness::copyDiskImage("small.dmg", "u.dmg");
    addSignature(path, entry.entries);
    const ut::RunResult result = harness::runCodesign({"-s", "-", path});
    CHECK_EQ(result.exitCode, 1);
    CHECK_EQ(result.err, path + ": is already signed\n");
  }
}
