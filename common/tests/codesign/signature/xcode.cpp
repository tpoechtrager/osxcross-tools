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
 *  exception for OpenSSL; see common/COPYING.                         *
 ***********************************************************************/

#include "common/codesign/signature/xcode.h"

#include <ctime>

#include "common/tests/harness/certificates.h"
#include "common/tests/harness/openssl.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

util::Bytes digest(const util::Bytes &data) {
  return util::toBytes(harness::runOpenSSL({"dgst", "-sha1", "-binary"},
                                           util::toString(data)).out);
}

// A thin Mach-O with LC_CODE_SIGNATURE, a CodeDirectory with three
// special slots and a signature from openssl cms -sign, with or without
// signed attributes.
util::Bytes makeExecutable(const harness::TestPKI &pki,
                           const util::Bytes &info,
                           const util::Bytes &resources,
                           const std::string &identifier,
                           bool attributes) {
  util::Bytes directory(48, 0);
  util::writeBE32(directory.data(), 0xfade0c02);
  util::writeBE32(directory.data() + 8, 0x20100);
  util::writeBE32(directory.data() + 20, 48);
  util::writeBE32(directory.data() + 24, 3);
  directory[36] = 20;
  directory[37] = 1;
  util::append(directory, identifier);
  directory.push_back(0);
  util::append(directory, digest(resources));
  util::append(directory, util::Bytes(20, 0));
  util::append(directory, digest(info));
  util::writeBE32(directory.data() + 4, directory.size());
  util::writeBE32(directory.data() + 16, directory.size());

  std::vector<std::string> command = {
      "cms", "-sign", "-binary", "-outform", "DER", "-signer",
      "software.pem", "-inkey", pki.leafKey, "-certfile",
      pki.intermediatePEM, "-md", attributes ? "sha256" : "sha1"};

  if (!attributes)
    command.push_back("-noattr");

  const std::string cms =
      harness::runOpenSSL(command, util::toString(directory)).out;

  const uint32_t size = 28 + directory.size() + 8 + cms.size();
  util::Bytes file(48, 0);
  util::writeLE32(file.data(), 0xfeedfacf);
  util::writeLE32(file.data() + 4, 0x01000007);
  util::writeLE32(file.data() + 12, 2);
  util::writeLE32(file.data() + 16, 1);
  util::writeLE32(file.data() + 20, 16);
  util::writeLE32(file.data() + 32, 0x1d);
  util::writeLE32(file.data() + 36, 16);
  util::writeLE32(file.data() + 40, 48);
  util::writeLE32(file.data() + 44, size);

  for (uint32_t word : {0xfade0cc0u, size, 2u, 0u, 28u, 0x10000u})
    util::appendBE32(file, word);

  util::appendBE32(file, 28 + directory.size());
  util::append(file, directory);
  util::appendBE32(file, 0xfade0b01);
  util::appendBE32(file, 8 + cms.size());
  util::append(file, cms);
  return file;
}

void issueSigner(const harness::TestPKI &pki, const std::string &marker) {
  harness::runOpenSSL({"req", "-new", "-key", pki.leafKey, "-subj",
                       "/CN=Software Signing", "-out", "software.csr"});
  REQUIRE(ut::writeFile(ut::tmpDir() + "/software.ext",
                        "basicConstraints=critical,CA:FALSE\n"
                        "keyUsage=critical,digitalSignature\n"
                        "extendedKeyUsage=critical,codeSigning\n" + marker));
  harness::runOpenSSL({"x509", "-req", "-in", "software.csr", "-CA",
                       pki.intermediatePEM, "-CAkey", pki.dir + "/int.key",
                       "-set_serial", "4", "-days", "1", "-out",
                       "software.pem", "-extfile", "software.ext"});
}

void checkXcodeSignatures(bool attributes) {
  const harness::TestPKI pki = harness::makeTestPKI();
  issueSigner(pki, "1.2.840.113635.100.6.22=ASN1:NULL\n");
  const util::Bytes root = util::toBytes(harness::runOpenSSL(
      {"x509", "-in", pki.rootPEM, "-outform", "DER"}).out);
  const std::string issuer = harness::runOpenSSL(
      {"x509", "-in", pki.intermediatePEM, "-outform", "DER"}).out;
  const std::string intermediate = util::toHex(util::toBytes(
      harness::runOpenSSL({"dgst", "-sha256", "-binary"}, issuer).out));
  const std::string id = "com.apple.dt.Xcode";
  const util::Bytes info = util::toBytes(
      "<plist version=\"1.0\"><dict><key>CFBundleIdentifier</key>"
      "<string>com.apple.dt.Xcode</string>"
      "<key>CFBundleShortVersionString</key><string>6.4</string>"
      "</dict></plist>");
  const util::Bytes resources = util::toBytes("signed resources");
  util::Bytes file = makeExecutable(pki, info, resources, id, attributes);
  signature::XcodeSignatureResult result;
  std::string error;
  const int64_t now = std::time(nullptr) + 2 * 86400;
  REQUIRE(signature::verifyXcodeSignature(file, info, resources, root, now,
                                          result, error, intermediate));
  CHECK_EQ(result.version, "6.4");
  CHECK_EQ(result.signer, "Software Signing");
  CHECK(result.signerNotAfter < now);
  CHECK(result.issuerNotAfter > now);
  CHECK(!signature::verifyXcodeSignature(file, info, resources, root, now,
                                         result, error));
  CHECK(!signature::verifyXcodeSignature(file, info, {}, root, now, result,
                                         error, intermediate));
  CHECK_CONTAINS(error, "CodeResources");
  CHECK(!signature::verifyXcodeSignature(file, {}, resources, root, now,
                                         result, error, intermediate));
  CHECK_CONTAINS(error, "Info.plist");
  // A byte of the first CodeDirectory (its flags), which starts after the
  // load command and the index of the signature.
  util::Bytes changed = file;
  changed[48 + 28 + 12] ^= 1;
  CHECK(!signature::verifyXcodeSignature(changed, info, resources, root, now,
                                         result, error, intermediate));
  CHECK_EQ(error, attributes
                      ? "the CMS signature does not match the CodeDirectory"
                      : "the CMS signature is not valid");
  file.back() ^= 1;
  CHECK(!signature::verifyXcodeSignature(file, info, resources, root, now,
                                         result, error, intermediate));
  CHECK_CONTAINS(error, "CMS signature");

  file = makeExecutable(pki, info, resources, "com.example.other",
                        attributes);
  CHECK(!signature::verifyXcodeSignature(file, info, resources, root, now,
                                         result, error, intermediate));
  CHECK_CONTAINS(error, "identifier");

  const util::Bytes other = util::toBytes(
      "<plist version=\"1.0\"><dict><key>CFBundleIdentifier</key>"
      "<string>com.example.other</string></dict></plist>");
  file = makeExecutable(pki, other, resources, id, attributes);
  CHECK(!signature::verifyXcodeSignature(file, other, resources, root, now,
                                         result, error, intermediate));
  CHECK_CONTAINS(error, "bundle identifier");

  issueSigner(pki, "");
  file = makeExecutable(pki, info, resources, id, attributes);
  CHECK(!signature::verifyXcodeSignature(file, info, resources, root, now,
                                         result, error, intermediate));
  CHECK_CONTAINS(error, "1.2.840.113635.100.6.22");
}

} // unnamed namespace

TEST("Xcode requires a trusted Software Signing certificate and both seals") {
  checkXcodeSignatures(/*attributes=*/false);
}

TEST("Xcode signatures with signed attributes pass the same checks") {
  checkXcodeSignatures(/*attributes=*/true);
}
