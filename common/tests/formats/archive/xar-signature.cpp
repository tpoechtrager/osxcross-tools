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

#include "common/formats/archive/xar-signature.h"

#include <algorithm>
#include <cstring>

#include "common/base/util/text.h"
#include "common/formats/archive/source.h"
#include "common/tests/harness/certificates.h"
#include "common/tests/harness/openssl.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

// Signed XAR archives in the layout of Apple's (see xar-signature.h), made
// here: the table is a stored zlib stream, and the openssl tool computes
// the digests and the RSA signature.

namespace {

const char *const RootExt = "basicConstraints=critical,CA:TRUE\n"
                            "keyUsage=critical,keyCertSign,cRLSign\n";
const char *const IntermediateExt =
    "basicConstraints=critical,CA:TRUE\n"
    "keyUsage=critical,keyCertSign,cRLSign\n"
    "extendedKeyUsage=1.2.840.113635.100.4.1\n"
    "1.2.840.113635.100.6.2.19=ASN1:NULL\n";
const char *const SignerExt =
    "basicConstraints=critical,CA:FALSE\n"
    "keyUsage=critical,digitalSignature\n"
    "extendedKeyUsage=critical,1.2.840.113635.100.4.1\n"
    "subjectKeyIdentifier=hash\n"
    "1.2.840.113635.100.6.1.29.2=ASN1:NULL\n";
const char *const Content = "the content of the archive\n";

// A zlib stream (RFC 1950) of stored deflate blocks (RFC 1951, 3.2.4).
std::string storeZlib(const std::string &data) {
  std::string out("\x78\x01", 2);
  size_t at = 0;

  do {
    const size_t piece = std::min<size_t>(data.size() - at, 65535);
    const bool last = at + piece == data.size();
    out += static_cast<char>(last ? 1 : 0);
    out += static_cast<char>(piece & 0xff);
    out += static_cast<char>(piece >> 8);
    out += static_cast<char>(~piece & 0xff);
    out += static_cast<char>((~piece >> 8) & 0xff);
    out += data.substr(at, piece);
    at += piece;
  } while (at < data.size());

  uint32_t a = 1, b = 0;

  for (unsigned char c : data) {
    a = (a + c) % 65521;
    b = (b + a) % 65521;
  }

  const uint32_t adler = (b << 16) | a;

  for (int shift = 24; shift >= 0; shift -= 8)
    out += static_cast<char>((adler >> shift) & 0xff);

  return out;
}

std::string readTmp(const std::string &name) {
  std::string data;
  REQUIRE(ut::readFile(ut::tmpDir() + "/" + name, data));
  return data;
}

// The hexadecimal SHA-1 of a file of ut::tmpDir(), from openssl.
std::string sha1Hex(const std::string &name) {
  const std::string out = harness::runOpenSSL(
                              {"dgst", "-sha1", "-r",
                               ut::tmpDir() + "/" + name})
                              .out;
  return out.substr(0, 40);
}

struct Archive {
  Archive()
      : signer("signer"), certificates({"signer", "int", "root"}),
        style("RSA"), signature(true), cms(false), checksum(true),
        memberChecksum(true) {}

  std::string signer; // the key that signs
  std::vector<std::string> certificates; // in <KeyInfo>
  std::string style;
  bool signature, cms, checksum, memberChecksum;
  std::string cmsSigner = "signer";
};

// The archive as bytes: header, table, heap (table digest at 0, RSA
// signature at 20, the member Content at 276, then the CMS signature in a
// slot with 16 bytes of zeros at its end).
std::string makeArchive(const Archive &spec) {
  REQUIRE(ut::writeFile(ut::tmpDir() + "/content", Content));
  const std::string contentSize = std::to_string(strlen(Content));
  std::string keyInfo;

  for (const std::string &name : spec.certificates)
    keyInfo += "<X509Certificate>" +
               util::encodeBase64(readTmp(name + ".der")) +
               "</X509Certificate>";

  std::string toc = "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<xar><toc>";

  if (spec.checksum)
    toc += "<checksum style=\"sha1\"><offset>0</offset><size>20</size>"
           "</checksum>";

  if (spec.signature)
    toc += "<signature style=\"" + spec.style +
           "\"><offset>20</offset><size>256</size><KeyInfo "
           "xmlns=\"http://www.w3.org/2000/09/xmldsig#\"><X509Data>" +
           keyInfo + "</X509Data></KeyInfo></signature>";

  // The CMS signature signs the table digest, which depends on the table;
  // its slot size is fixed first, as xar does.
  const size_t cmsSlot = 8192;

  if (spec.cms)
    toc += "<x-signature style=\"CMS\"><offset>" +
           std::to_string(276 + strlen(Content)) + "</offset><size>" +
           std::to_string(cmsSlot) + "</size></x-signature>";

  toc += "<file id=\"1\"><name>Content</name><type>file</type><data>"
         "<offset>276</offset><length>" +
         contentSize + "</length><size>" + contentSize +
         "</size><encoding style=\"application/octet-stream\"/>";

  if (spec.memberChecksum)
    toc += "<archived-checksum style=\"sha1\">" + sha1Hex("content") +
           "</archived-checksum><extracted-checksum style=\"sha1\">" +
           sha1Hex("content") + "</extracted-checksum>";

  toc += "</data></file></toc></xar>\n";

  const std::string compressed = storeZlib(toc);
  const std::string d = ut::tmpDir() + "/";
  REQUIRE(ut::writeFile(d + "toc.z", compressed));
  harness::runOpenSSL({"dgst", "-sha1", "-binary", "-out", d + "toc.sha1",
                       d + "toc.z"});
  harness::runOpenSSL({"pkeyutl", "-sign", "-inkey", d + spec.signer + ".key",
                       "-in", d + "toc.sha1", "-pkeyopt", "digest:sha1",
                       "-out", d + "toc.sig"});
  const std::string digest = readTmp("toc.sha1");
  const std::string signature = readTmp("toc.sig");
  REQUIRE(digest.size() == 20);
  REQUIRE(signature.size() == 256);

  std::string header("xar!\x00\x1c\x00\x01", 8);

  for (uint64_t value : {static_cast<uint64_t>(compressed.size()),
                         static_cast<uint64_t>(toc.size())}) {
    for (int shift = 56; shift >= 0; shift -= 8)
      header += static_cast<char>((value >> shift) & 0xff);
  }

  header += std::string("\x00\x00\x00\x01", 4); // SHA-1
  std::string cms;

  if (spec.cms) {
    // A signer identified by key identifier (-keyid), as in Apple's.
    harness::runOpenSSL({"cms", "-sign", "-binary", "-nosmimecap", "-keyid",
                         "-md", "sha256", "-in", d + "toc.sha1", "-signer",
                         d + spec.cmsSigner + ".pem", "-inkey",
                         d + spec.cmsSigner + ".key", "-certfile",
                         d + "int.pem", "-outform", "DER", "-out",
                         d + "toc.cms"});
    cms = readTmp("toc.cms");
    REQUIRE(cms.size() + 16 <= cmsSlot);
    cms.resize(cmsSlot, '\0');
  }

  return header + compressed + digest + signature + Content + cms;
}

void makePKI(const std::string &prefix = std::string()) {
  harness::makeCertificate(prefix + "root", "", RootExt);
  harness::makeCertificate(prefix + "int", prefix + "root", IntermediateExt);
  harness::makeCertificate(prefix + "signer", prefix + "int", SignerExt);
}

archive::XarTrust makeTrust(const std::string &root = "root") {
  archive::XarTrust trust = archive::getAppleSoftwareUpdateTrust(0);
  trust.anchors = {util::toBytes(readTmp(root + ".der"))};
  x509::Certificate signer;
  std::string error;
  REQUIRE(x509::parseCertificate(util::toBytes(readTmp("signer.der")), signer,
                                 error));
  trust.policy.time = signer.notBefore + 60;
  return trust;
}

archive::XarSignatureStatus check(const std::string &bytes,
                                  const archive::XarTrust &trust,
                                  archive::XarSignatureResult &result,
                                  std::string &error) {
  const util::Bytes data = util::toBytes(bytes);
  archive::MemorySource source(data);
  archive::XarReader reader;
  REQUIRE(reader.open(source, error));
  return archive::verifyXarSignature(reader, trust, result, error);
}

bool checkMembers(const std::string &bytes, std::string &error) {
  const util::Bytes data = util::toBytes(bytes);
  archive::MemorySource source(data);
  archive::XarReader reader;
  REQUIRE(reader.open(source, error));
  return archive::verifyXarMembers(reader, error);
}

} // unnamed namespace

TEST("a signed XAR archive and its members pass") {
  harness::requireOpenSSL();
  makePKI();
  archive::XarSignatureResult result;
  std::string error;
  const std::string bytes = makeArchive(Archive());

  CHECK(check(bytes, makeTrust(), result, error) ==
        archive::XAR_SIGNATURE_VALID);
  CHECK_EQ(result.signer, "Test signer");
  CHECK(!result.checkedCms);
  CHECK(checkMembers(bytes, error));

  // Only the intermediate in the archive: the root comes from the anchors.
  Archive spec;
  spec.certificates = {"signer", "int"};
  CHECK(check(makeArchive(spec), makeTrust(), result, error) ==
        archive::XAR_SIGNATURE_VALID);

  spec = Archive();
  spec.cms = true;
  CHECK(check(makeArchive(spec), makeTrust(), result, error) ==
        archive::XAR_SIGNATURE_VALID);
  CHECK(result.checkedCms);
}

TEST("CMS signatures of XAR archives that fail") {
  harness::requireOpenSSL();
  makePKI();
  archive::XarSignatureResult result;
  std::string error;
  Archive spec;
  spec.cms = true;
  const std::string bytes = makeArchive(spec);

  // A byte of the CMS signature value, near the end of the DER data (the
  // slot ends with zeros; the value is before the unsigned attributes,
  // of which there are none here).
  const size_t slotStart = bytes.size() - 8192;
  size_t end = bytes.size();

  while (end > slotStart && bytes[end - 1] == 0)
    --end;

  std::string changed = bytes;
  changed[end - 10] ^= 1;
  CHECK(check(changed, makeTrust(), result, error) ==
        archive::XAR_SIGNATURE_INVALID);
  CHECK_CONTAINS(error, "the CMS signature");

  // Data after the DER element in the slot.
  changed = bytes;
  changed[bytes.size() - 1] = 1;
  CHECK(check(changed, makeTrust(), result, error) ==
        archive::XAR_SIGNATURE_INVALID);
  CHECK_CONTAINS(error, "data after the CMS signature");

  // A CMS signer for another purpose, with a valid RSA signature.
  harness::makeCertificate("codesigner", "int",
                           "basicConstraints=critical,CA:FALSE\n"
                           "keyUsage=critical,digitalSignature\n"
                           "extendedKeyUsage=critical,codeSigning\n"
                           "subjectKeyIdentifier=hash\n"
                           "1.2.840.113635.100.6.1.29.2=ASN1:NULL\n");
  spec.cmsSigner = "codesigner";
  CHECK(check(makeArchive(spec), makeTrust(), result, error) ==
        archive::XAR_SIGNATURE_UNTRUSTED);
  CHECK_CONTAINS(error, "untrusted signer of the CMS signature");
}

TEST("changed XAR archives fail") {
  harness::requireOpenSSL();
  makePKI();
  archive::XarSignatureResult result;
  std::string error;
  const std::string bytes = makeArchive(Archive());

  // The last byte is in the member, which the signature covers only
  // through its checksum.
  std::string changed = bytes;
  changed[changed.size() - 1] ^= 1;
  CHECK(check(changed, makeTrust(), result, error) ==
        archive::XAR_SIGNATURE_VALID);
  CHECK(!checkMembers(changed, error));
  CHECK_CONTAINS(error, "Content: the archived data does not match the sha1 "
                        "checksum of the table");

  // A byte of the signature (heap offset 20 + 100).
  changed = bytes;
  changed[changed.size() - strlen(Content) - 256 + 100] ^= 1;
  CHECK(check(changed, makeTrust(), result, error) ==
        archive::XAR_SIGNATURE_INVALID);
  CHECK_CONTAINS(error, "does not match the table of contents");

  // Signed by another key than the certificate's.
  makePKI("other-");
  Archive spec;
  spec.signer = "other-signer";
  CHECK(check(makeArchive(spec), makeTrust(), result, error) ==
        archive::XAR_SIGNATURE_INVALID);
}

TEST("XAR signers that are not trusted") {
  harness::requireOpenSSL();
  makePKI();
  makePKI("other-");
  archive::XarSignatureResult result;
  std::string error;
  const std::string bytes = makeArchive(Archive());

  CHECK(check(bytes, makeTrust("other-root"), result, error) ==
        archive::XAR_SIGNATURE_UNTRUSTED);
  CHECK_CONTAINS(error, "untrusted signer");

  archive::XarTrust trust = makeTrust();
  trust.policy.time += 20 * 365 * 86400LL;
  CHECK(check(bytes, trust, result, error) ==
        archive::XAR_SIGNATURE_UNTRUSTED);
  CHECK_CONTAINS(error, "has expired");

  harness::makeCertificate("codesigner", "int",
                           "basicConstraints=critical,CA:FALSE\n"
                           "keyUsage=critical,digitalSignature\n"
                           "extendedKeyUsage=critical,codeSigning\n"
                           "1.2.840.113635.100.6.1.29.2=ASN1:NULL\n");
  Archive spec;
  spec.signer = "codesigner";
  spec.certificates = {"codesigner", "int"};
  CHECK(check(makeArchive(spec), makeTrust(), result, error) ==
        archive::XAR_SIGNATURE_UNTRUSTED);
  CHECK_CONTAINS(error, "is not valid for the purpose");
}

TEST("XAR archives without a usable signature") {
  harness::requireOpenSSL();
  makePKI();
  archive::XarSignatureResult result;
  std::string error;

  Archive spec;
  spec.signature = false;
  CHECK(check(makeArchive(spec), makeTrust(), result, error) ==
        archive::XAR_SIGNATURE_MISSING);

  spec = Archive();
  spec.checksum = false;
  CHECK(check(makeArchive(spec), makeTrust(), result, error) ==
        archive::XAR_SIGNATURE_MISSING);
  CHECK_CONTAINS(error, "no SHA-1 or SHA-256 checksum");

  spec = Archive();
  spec.style = "DSA";
  CHECK(check(makeArchive(spec), makeTrust(), result, error) ==
        archive::XAR_SIGNATURE_UNSUPPORTED);

  spec = Archive();
  spec.certificates.clear();
  CHECK(check(makeArchive(spec), makeTrust(), result, error) ==
        archive::XAR_SIGNATURE_INVALID);

  spec = Archive();
  spec.memberChecksum = false;
  CHECK(!checkMembers(makeArchive(spec), error));
  CHECK_CONTAINS(error, "no SHA-1 or SHA-256 checksum of the archived data");
}
