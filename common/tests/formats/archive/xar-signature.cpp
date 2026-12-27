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
#include <ctime>

#include "common/base/util/text.h"
#include "common/crypto/cms/cms.h"
#include "common/crypto/crypto.h"
#include "common/formats/archive/source.h"
#include "common/tests/harness/certificates.h"
#include "common/tests/harness/openssl.h"
#include "common/tests/harness/timestamps.h"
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
  // The CMS signature of cms::signPackage(): the layout of Apple's
  // productsign (SHA-1, BER with indefinite lengths) with the signer
  // 'cmsSigner' and the chain int.pem.
  bool packageCms = false;
  std::string cmsIntermediate = "int";
  std::string cmsSigner = "signer";
  std::string memberStyle = "sha1";
  int64_t signingTime = 1700000000; // of the CMS signature of 'packageCms'
  // The directory of a time-stamp authority: the CMS signature is made by
  // cms::sign() with a token of the authority, instead of by openssl.
  std::string tsa;
  // The data that the token stamps; empty for the CMS signature.
  std::string stampedData;
  // The CMS signature of openssl holds the signed content.
  bool attachedCms = false;
  // The CMS signature of openssl has no signed attributes.
  bool directCms = false;
  std::string cmsDigest = "sha256"; // of openssl
  // The RSA signature is over the SHA-1 of the table digest, as in some old
  // packages.
  bool oldRsa = false;
  bool sha256Table = false; // a SHA-256 digest of the table instead of SHA-1
};

x509::Identity readIdentity(const std::string &name,
                            const std::string &intermediate = "int") {
  std::string data, error;

  for (const char *file : {".key", ".pem"})
    data += readTmp(name + file);

  data += readTmp(intermediate + ".pem");
  x509::KeyFile contents;
  REQUIRE(x509::readKeyFile(util::toBytes(data), "", contents, error) ==
          x509::PKCS12_OK);
  const std::vector<x509::Identity> identities =
      x509::buildIdentities(contents);
  REQUIRE(identities.size() == 1);
  return identities.front();
}

// The CMS signature with a time-stamp token, from cms::sign().
std::string signStamped(const Archive &spec, const std::string &digest) {
  const util::Bytes content = util::toBytes(digest);
  cms::CodeDirectoryHash hash;
  hash.hashType = 2;
  hash.hash = crypto::hash(crypto::SHA256, content);
  const std::string tsa = spec.tsa;
  const std::string other = spec.stampedData;
  util::Bytes der;
  std::string error;
  REQUIRE(cms::sign(
      readIdentity(spec.cmsSigner, spec.cmsIntermediate), content, {hash},
      1700000000, der, error,
      [tsa, other](const util::Bytes &signature, util::Bytes &token,
                   std::string &) {
        token = harness::makeTimestampToken(
            tsa, other.empty() ? signature : util::toBytes(other));
        return true;
      }));
  // cms::sign() writes indefinite lengths; Apple's CMS signatures in
  // packages have definite ones, which openssl writes.
  const std::string d = ut::tmpDir() + "/";
  REQUIRE(ut::writeFile(d + "stamped.ber", util::toString(der)));
  harness::runOpenSSL({"cms", "-cmsout", "-inform", "DER", "-in",
                       d + "stamped.ber", "-outform", "DER", "-out",
                       d + "stamped.der"});
  return readTmp("stamped.der");
}

// The archive as bytes: header, table, heap (table digest at 0, RSA
// signature at 20, the member Content at 276, then the CMS signature in a
// slot with 16 bytes of zeros at its end). The offsets after the digest move
// with a SHA-256 table digest.
std::string makeArchive(const Archive &spec) {
  REQUIRE(ut::writeFile(ut::tmpDir() + "/content", Content));
  const std::string contentSize = std::to_string(strlen(Content));
  std::string keyInfo;

  for (const std::string &name : spec.certificates)
    keyInfo += "<X509Certificate>" +
               util::encodeBase64(readTmp(name + ".der")) +
               "</X509Certificate>";

  std::string toc = "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<xar><toc>";

  const std::string tableStyle = spec.sha256Table ? "sha256" : "sha1";
  const size_t digestSize = spec.sha256Table ? 32 : 20;
  // The RSA signature follows the table digest, and the member follows it.
  const std::string contentOffset = std::to_string(digestSize + 256);

  if (spec.checksum)
    toc += "<checksum style=\"" + tableStyle + "\"><offset>0</offset><size>" +
           std::to_string(digestSize) + "</size></checksum>";

  if (spec.signature)
    toc += "<signature style=\"" + spec.style + "\"><offset>" +
           std::to_string(digestSize) + "</offset><size>256</size><KeyInfo "
           "xmlns=\"http://www.w3.org/2000/09/xmldsig#\"><X509Data>" +
           keyInfo + "</X509Data></KeyInfo></signature>";

  // The CMS signature signs the table digest, which depends on the table;
  // its slot size is fixed first, as xar does.
  const size_t cmsSlot = 8192;

  if (spec.cms)
    toc += "<x-signature style=\"CMS\"><offset>" +
           std::to_string(digestSize + 256 + strlen(Content)) +
           "</offset><size>" +
           std::to_string(cmsSlot) + "</size></x-signature>";

  toc += "<file id=\"1\"><name>Content</name><type>file</type><data>"
         "<offset>" +
         contentOffset + "</offset><length>" +
         contentSize + "</length><size>" + contentSize +
         "</size><encoding style=\"application/octet-stream\"/>";

  if (spec.memberChecksum)
    toc += "<archived-checksum style=\"" + spec.memberStyle + "\">" +
           sha1Hex("content") + "</archived-checksum><extracted-checksum "
           "style=\"" + spec.memberStyle + "\">" + sha1Hex("content") +
           "</extracted-checksum>";

  toc += "</data></file></toc></xar>\n";

  const std::string compressed = storeZlib(toc);
  const std::string d = ut::tmpDir() + "/";
  REQUIRE(ut::writeFile(d + "toc.z", compressed));
  harness::runOpenSSL({"dgst", "-" + tableStyle, "-binary", "-out",
                       d + "toc.sha1", d + "toc.z"});

  if (spec.oldRsa)
    harness::runOpenSSL({"dgst", "-sha1", "-binary", "-out", d + "toc.outer",
                         d + "toc.sha1"});

  const std::string signedFile = spec.oldRsa ? "toc.outer" : "toc.sha1";
  harness::runOpenSSL({"pkeyutl", "-sign", "-inkey", d + spec.signer + ".key",
                       "-in", d + signedFile,
                       "-pkeyopt", "digest:" + tableStyle, "-out",
                       d + "toc.sig"});
  const std::string digest = readTmp("toc.sha1");
  const std::string signature = readTmp("toc.sig");
  REQUIRE(digest.size() == digestSize);
  REQUIRE(signature.size() == 256);

  std::string header("xar!\x00\x1c\x00\x01", 8);

  for (uint64_t value : {static_cast<uint64_t>(compressed.size()),
                         static_cast<uint64_t>(toc.size())}) {
    for (int shift = 56; shift >= 0; shift -= 8)
      header += static_cast<char>((value >> shift) & 0xff);
  }

  header += std::string("\x00\x00\x00\x01", 4); // SHA-1
  std::string cms;

  if (spec.cms && !spec.tsa.empty()) {
    cms = signStamped(spec, digest);
    REQUIRE(cms.size() + 16 <= cmsSlot);
    cms.resize(cmsSlot, '\0');
  } else if (spec.cms && spec.packageCms) {
    util::Bytes der;
    std::string error;
    REQUIRE(cms::signPackage(
        readIdentity(spec.cmsSigner, spec.cmsIntermediate),
        util::toBytes(digest), spec.signingTime, der, error));
    cms = util::toString(der);
    REQUIRE(cms.size() + 16 <= cmsSlot);
    cms.resize(cmsSlot, '\0');
  } else if (spec.cms) {
    // A signer identified by key identifier (-keyid), as in Apple's.
    std::vector<std::string> command = {
        "cms", "-sign", "-binary", "-nosmimecap", "-keyid", "-md",
        spec.cmsDigest,
        "-in", d + "toc.sha1", "-signer", d + spec.cmsSigner + ".pem",
        "-inkey", d + spec.cmsSigner + ".key", "-certfile", d + "int.pem",
        "-outform", "DER", "-out", d + "toc.cms"};

    if (spec.attachedCms)
      command.push_back("-nodetach");

    if (spec.directCms)
      command.push_back("-noattr");

    harness::runOpenSSL(command);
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
  trust.time = signer.notBefore + 60;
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

archive::XarSignatureStatus inspect(const std::string &bytes,
                                    const archive::XarTrust &trust,
                                    archive::XarSignatureDetail &detail,
                                    std::string &error) {
  const util::Bytes data = util::toBytes(bytes);
  archive::MemorySource source(data);
  archive::XarReader reader;
  REQUIRE(reader.open(source, error));
  return archive::inspectXarSignature(reader, trust, detail, error);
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
  CHECK(result.checkedRsa && !result.checkedCms);
  CHECK(checkMembers(bytes, error));

  // The style in capitals, as in the packages of Xcode 3.2.6.
  Archive capitals;
  capitals.memberStyle = "SHA1";
  CHECK(checkMembers(makeArchive(capitals), error));
  CHECK(check(makeArchive(capitals), makeTrust(), result, error) ==
        archive::XAR_SIGNATURE_VALID);

  // Only the intermediate in the archive: the root comes from the anchors.
  Archive spec;
  spec.certificates = {"signer", "int"};
  CHECK(check(makeArchive(spec), makeTrust(), result, error) ==
        archive::XAR_SIGNATURE_VALID);

  spec = Archive();
  spec.cms = true;
  CHECK(check(makeArchive(spec), makeTrust(), result, error) ==
        archive::XAR_SIGNATURE_VALID);
  CHECK(result.checkedRsa && result.checkedCms);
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

  // A valid CMS signature without signed attributes.
  spec.directCms = true;
  CHECK(check(makeArchive(spec), makeTrust(), result, error) ==
        archive::XAR_SIGNATURE_INVALID);
  CHECK_CONTAINS(error, "invalid signed attributes");
  spec.directCms = false;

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
  trust.time += 20 * 365 * 86400LL;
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
  CHECK_EQ(error, "the archive has no RSA or CMS signature");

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

namespace {

x509::Certificate readCertificate(const std::string &name) {
  x509::Certificate certificate;
  std::string error;
  REQUIRE(x509::parseCertificate(util::toBytes(readTmp(name + ".der")),
                                 certificate, error));
  return certificate;
}

// The date as strftime writes it, not as the library does.
std::string dateOf(int64_t seconds) {
  const time_t time = static_cast<time_t>(seconds);
  struct tm parts;
  REQUIRE(gmtime_r(&time, &parts) != nullptr);
  char buffer[32];
  REQUIRE(strftime(buffer, sizeof(buffer), "%Y-%m-%d", &parts) == 10);
  return buffer;
}

// A PKI whose root outlives the others, so that the signer can expire
// while the anchor is valid. The intermediate lives 1000 days, the signer
// 3650.
void makeLongPKI() {
  harness::makeCertificate("root", "", RootExt, "9000");
  harness::makeCertificate("int", "root", IntermediateExt, "1000");
  harness::makeCertificate("signer", "int", SignerExt);
}

bool hasNotBefore() {
  // LibreSSL has neither the option nor "req -help".
  return harness::isOpenSSL3() &&
         harness::runOpenSSL({"req", "-help"}).err.find("-not_before") !=
             std::string::npos;
}

} // unnamed namespace

TEST("the text for a signature with a valid certificate") {
  harness::requireOpenSSL();
  makeLongPKI();
  archive::XarSignatureResult result;
  std::string error;
  const x509::Certificate signer = readCertificate("signer");

  CHECK(check(makeArchive(Archive()), makeTrust(), result, error) ==
        archive::XAR_SIGNATURE_VALID);
  CHECK_EQ(result.issuer, "Test int");
  CHECK_EQ(result.signedAt, 0);
  CHECK_EQ(archive::describeXarSignature(result, true),
           "Apple signature: ok (certificate \"Test signer\", Test int, "
           "valid until " +
               dateOf(signer.notAfter) + ")");
}

TEST("expired certificates without a time-stamp") {
  harness::requireOpenSSL();
  makeLongPKI();
  archive::XarSignatureResult result;
  std::string error;
  const std::string bytes = makeArchive(Archive());
  const x509::Certificate signer = readCertificate("signer");
  const x509::Certificate intermediate = readCertificate("int");

  // The intermediate has expired, the signer has not.
  archive::XarTrust trust = makeTrust();
  trust.time = intermediate.notAfter + 86400;
  REQUIRE(trust.time < signer.notAfter);
  CHECK(check(bytes, trust, result, error) == archive::XAR_SIGNATURE_VALID);
  CHECK_EQ(archive::describeXarSignature(result, true),
           "Apple signature: ok, but the CA certificate has expired "
           "(certificate \"Test signer\", Test int, valid until " +
               dateOf(signer.notAfter) + ", CA expired " +
               dateOf(intermediate.notAfter) + ")");

  // Both have.
  trust.time = signer.notAfter + 86400;
  CHECK(check(bytes, trust, result, error) == archive::XAR_SIGNATURE_VALID);
  CHECK_EQ(archive::describeXarSignature(result, true),
           "Apple signature: ok, but the certificates have expired "
           "(certificate \"Test signer\", Test int, expired " +
               dateOf(signer.notAfter) + ", CA expired " +
               dateOf(intermediate.notAfter) + ")");
  CHECK_EQ(archive::describeXarSignature(result, false),
           "Apple signature, but the certificates have expired "
           "(certificate \"Test signer\", Test int, expired " +
               dateOf(signer.notAfter) + ", CA expired " +
               dateOf(intermediate.notAfter) + ")");

  // The signer only: an intermediate that lives as long.
  harness::makeCertificate("int", "root", IntermediateExt, "5000");
  harness::makeCertificate("signer", "int", SignerExt);
  const x509::Certificate shortSigner = readCertificate("signer");
  trust.time = shortSigner.notAfter + 86400;
  CHECK(check(makeArchive(Archive()), trust, result, error) ==
        archive::XAR_SIGNATURE_VALID);
  CHECK_EQ(archive::describeXarSignature(result, true),
           "Apple signature: ok, but the certificate has expired "
           "(certificate \"Test signer\", Test int, expired " +
               dateOf(shortSigner.notAfter) + ")");

  // Not yet valid is an error, and so is an expired anchor.
  trust.time = shortSigner.notBefore - 86400;
  CHECK(check(makeArchive(Archive()), trust, result, error) ==
        archive::XAR_SIGNATURE_UNTRUSTED);
  CHECK_CONTAINS(error, "is not valid yet");
  trust.time = readCertificate("root").notAfter + 86400;
  CHECK(check(makeArchive(Archive()), trust, result, error) ==
        archive::XAR_SIGNATURE_UNTRUSTED);
  CHECK_CONTAINS(error, "\"Test root\" has expired");

  // A signer issued after its intermediate expired.
  if (!hasNotBefore())
    SKIP("openssl req has no -not_before");

  harness::makeCertificate("int", "root", IntermediateExt, "1");
  harness::makeCertificate("signer", "int", SignerExt, "3650",
                           {"-not_before", "20400101000000Z", "-not_after",
                            "20450101000000Z"});
  trust.time = readCertificate("signer").notBefore + 86400;
  CHECK(check(makeArchive(Archive()), trust, result, error) ==
        archive::XAR_SIGNATURE_UNTRUSTED);
  CHECK_CONTAINS(error, "was issued outside the validity of");
}

TEST("a time-stamp makes an expired signer valid") {
  harness::requireOpenSSL();
  makeLongPKI();
  const std::string tsa = harness::makeAppleTSA("tsa", "root");
  archive::XarSignatureResult result;
  std::string error;
  Archive spec;
  spec.cms = true;
  spec.tsa = tsa;
  const std::string bytes = makeArchive(spec);
  const x509::Certificate signer = readCertificate("signer");
  const x509::Certificate intermediate = readCertificate("int");

  // Now: both the signer and the intermediate are valid.
  archive::XarTrust trust = makeTrust();
  trust.time = static_cast<int64_t>(time(nullptr));
  CHECK(check(bytes, trust, result, error) == archive::XAR_SIGNATURE_VALID);
  CHECK(result.checkedCms);
  CHECK(result.signedAt != 0);
  CHECK(result.signedAt >= trust.time - 120 &&
        result.signedAt <= trust.time + 120);
  CHECK_EQ(archive::describeXarSignature(result, true),
           "Apple signature: ok (certificate \"Test signer\", Test int, "
           "valid until " +
               dateOf(signer.notAfter) + ")");

  // Later: the signer and the intermediate have expired, and the token
  // shows that the signature is older.
  trust.time = signer.notAfter + 86400;
  CHECK(check(bytes, trust, result, error) == archive::XAR_SIGNATURE_VALID);
  CHECK(result.signedAt != 0);
  CHECK_EQ(archive::describeXarSignature(result, true),
           "Apple signature: ok, valid when signed on " +
               dateOf(result.signedAt) +
               " (certificate \"Test signer\", Test int, expired " +
               dateOf(signer.notAfter) + ", CA expired " +
               dateOf(intermediate.notAfter) + ")");

  // The anchor is checked at the time of the token as well.
  trust.time = readCertificate("root").notAfter + 86400;
  CHECK(check(bytes, trust, result, error) == archive::XAR_SIGNATURE_VALID);

  // A clock far behind the time-stamp.
  trust.time = static_cast<int64_t>(time(nullptr)) - 3 * 86400;
  CHECK(check(bytes, trust, result, error) == archive::XAR_SIGNATURE_INVALID);
  CHECK_CONTAINS(error, "the time-stamp is in the future");
}

TEST("time-stamps that are not accepted") {
  harness::requireOpenSSL();
  makeLongPKI();
  makePKI("other-");
  archive::XarSignatureResult result;
  std::string error;
  archive::XarTrust trust = makeTrust();
  trust.time = static_cast<int64_t>(time(nullptr));

  // An authority under another root.
  Archive spec;
  spec.cms = true;
  spec.tsa = harness::makeAppleTSA("othertsa", "other-root");
  CHECK(check(makeArchive(spec), trust, result, error) ==
        archive::XAR_SIGNATURE_UNTRUSTED);
  CHECK_CONTAINS(error, "untrusted time-stamp authority");

  // An authority whose intermediate lacks the marker of the time-stamp CA.
  spec.tsa = harness::makeAppleTSA("plaintsa", "root", "");
  CHECK(check(makeArchive(spec), trust, result, error) ==
        archive::XAR_SIGNATURE_UNTRUSTED);
  CHECK_CONTAINS(error, "lacks the extension 1.2.840.113635.100.6.2.9");

  // A token of other data is no error of the chains but of the token.
  spec.tsa = harness::makeAppleTSA("tsa", "root");
  spec.stampedData = "not the signature";
  CHECK(check(makeArchive(spec), trust, result, error) ==
        archive::XAR_SIGNATURE_INVALID);
  CHECK_CONTAINS(error, "invalid time-stamp token");

  // A signer that was not valid yet when it was stamped. The test
  // authority stamps the current time.
  if (!hasNotBefore())
    SKIP("openssl req has no -not_before");

  harness::makeCertificate("signer", "int", SignerExt, "3650",
                           {"-not_before", "20400101000000Z", "-not_after",
                            "20450101000000Z"});
  spec.stampedData.clear();
  trust.time = readCertificate("signer").notBefore + 86400;
  CHECK(check(makeArchive(spec), trust, result, error) ==
        archive::XAR_SIGNATURE_UNTRUSTED);
  CHECK_CONTAINS(error, "is not valid yet");
}

TEST("the RSA signer uses the time-stamp only when it made the CMS signature") {
  harness::requireOpenSSL();
  makeLongPKI();
  harness::makeCertificate("signer2", "int", SignerExt);
  Archive spec;
  spec.cms = true;
  spec.tsa = harness::makeAppleTSA("tsa", "root");
  archive::XarSignatureResult result;
  std::string error;
  archive::XarTrust trust = makeTrust();
  trust.time = static_cast<int64_t>(time(nullptr));

  CHECK(check(makeArchive(spec), trust, result, error) ==
        archive::XAR_SIGNATURE_VALID);
  CHECK(result.signedAt != 0);

  spec.cmsSigner = "signer2";
  CHECK(check(makeArchive(spec), trust, result, error) ==
        archive::XAR_SIGNATURE_VALID);
  CHECK_EQ(result.signedAt, 0);
}

namespace {

// An archive with a CMS signature and a time-stamp and no RSA signature, as
// the Command Line Tools for Xcode 27.3.
Archive cmsOnlyArchive() {
  Archive spec;
  spec.signature = false;
  spec.cms = true;
  spec.tsa = harness::makeAppleTSA("tsa", "root");
  return spec;
}

// The slot of the CMS signature is at the end of the archive.
const size_t CmsSlot = 8192;

// The offset of the value of the first RSA signature (256 bytes) in an OCTET
// STRING of the slot, which is that of the signer; those of certificates
// are BIT STRINGs.
size_t findCmsValue(const std::string &bytes) {
  const size_t at = bytes.find(std::string("\x04\x82\x01\x00", 4),
                               bytes.size() - CmsSlot);
  REQUIRE(at != std::string::npos);
  return at + 4;
}

} // unnamed namespace

TEST("a CMS signature with a time-stamp is enough") {
  harness::requireOpenSSL();
  makeLongPKI();
  const std::string bytes = makeArchive(cmsOnlyArchive());
  const x509::Certificate signer = readCertificate("signer");
  archive::XarTrust trust = makeTrust();
  trust.time = static_cast<int64_t>(time(nullptr));
  const util::Bytes data = util::toBytes(bytes);
  archive::MemorySource source(data);
  archive::XarReader reader;
  std::string error;
  REQUIRE(reader.open(source, error));
  archive::XarSignatureDetail detail;
  REQUIRE(archive::inspectXarSignature(reader, trust, detail, error) ==
          archive::XAR_SIGNATURE_VALID);
  CHECK(!detail.rsaValid && detail.hasCms && detail.cmsValid);
  CHECK(detail.timestamp != 0 && detail.timestampTrusted);
  CHECK_EQ(detail.policy, "software update");
  REQUIRE(detail.path.size() == 3u);
  CHECK(detail.path.front().der == signer.der);
  REQUIRE(!detail.chain.empty());
  CHECK(detail.chain.front().der == signer.der);
  CHECK(!detail.certificates.empty());
  CHECK(!detail.result.checkedRsa && detail.result.checkedCms);
  CHECK_EQ(detail.result.signer, "Test signer");
  CHECK_EQ(detail.result.issuer, "Test int");
  CHECK_EQ(detail.result.signedAt, detail.timestamp);
  CHECK(checkMembers(bytes, error));
  std::string changed = bytes;
  changed[bytes.size() - CmsSlot - 1] ^= 1;
  CHECK(!checkMembers(changed, error));

  // The time-stamp keeps the signature valid when the signer has expired.
  archive::XarSignatureResult result;
  trust.time = signer.notAfter + 86400;
  CHECK(check(bytes, trust, result, error) == archive::XAR_SIGNATURE_VALID);
  CHECK_CONTAINS(archive::describeXarSignature(result, true),
                 "ok, valid when signed on " + dateOf(result.signedAt) +
                     " (certificate \"Test signer\", Test int, expired ");
}

TEST("CMS signatures that are not enough without an RSA signature") {
  harness::requireOpenSSL();
  makeLongPKI();
  makePKI("other-");
  const Archive good = cmsOnlyArchive();
  const std::string bytes = makeArchive(good);
  archive::XarTrust trust = makeTrust();
  trust.time = static_cast<int64_t>(time(nullptr));
  archive::XarSignatureResult result;
  std::string error;
  REQUIRE(check(bytes, trust, result, error) ==
          archive::XAR_SIGNATURE_VALID);

  // The valid CMS signature of another table.
  Archive spec = good;
  spec.memberStyle = "SHA1";
  std::string changed = makeArchive(spec);
  REQUIRE(check(changed, trust, result, error) ==
          archive::XAR_SIGNATURE_VALID);
  changed = changed.substr(0, changed.size() - CmsSlot) +
            bytes.substr(bytes.size() - CmsSlot);
  CHECK(check(changed, trust, result, error) ==
        archive::XAR_SIGNATURE_INVALID);
  CHECK_CONTAINS(error, "the CMS signature");
  CHECK_EQ(result.signer, "");

  // Another signature value.
  changed = bytes;
  changed[findCmsValue(bytes) + 100] ^= 1;
  CHECK(check(changed, trust, result, error) ==
        archive::XAR_SIGNATURE_INVALID);
  CHECK_CONTAINS(error, "the CMS signature is not valid");

  // No time-stamp, from a signer that is valid now, and later when it has
  // expired.
  spec = good;
  spec.tsa.clear();
  changed = makeArchive(spec);
  CHECK(check(changed, trust, result, error) ==
        archive::XAR_SIGNATURE_UNTRUSTED);
  CHECK_CONTAINS(error, "needs a time-stamp");
  archive::XarTrust later = trust;
  later.time = readCertificate("signer").notAfter + 86400;
  CHECK(check(changed, later, result, error) ==
        archive::XAR_SIGNATURE_UNTRUSTED);

  // A CMS signature that holds the content.
  spec.attachedCms = true;
  CHECK(check(makeArchive(spec), trust, result, error) ==
        archive::XAR_SIGNATURE_INVALID);
  CHECK_CONTAINS(error, "not a detached signature");

  // A time-stamp of an authority under another root, of one without the
  // marker, and of other data.
  spec = good;
  spec.tsa = harness::makeAppleTSA("othertsa", "other-root");
  CHECK(check(makeArchive(spec), trust, result, error) ==
        archive::XAR_SIGNATURE_UNTRUSTED);
  CHECK_CONTAINS(error, "untrusted time-stamp authority");
  spec.tsa = harness::makeAppleTSA("plaintsa", "root", "");
  CHECK(check(makeArchive(spec), trust, result, error) ==
        archive::XAR_SIGNATURE_UNTRUSTED);
  CHECK_CONTAINS(error, "untrusted time-stamp authority");
  spec = good;
  spec.stampedData = "not the signature";
  CHECK(check(makeArchive(spec), trust, result, error) ==
        archive::XAR_SIGNATURE_INVALID);
  CHECK_CONTAINS(error, "invalid time-stamp token");

  // A signer without the marker, and one of another CA with the same
  // extensions.
  harness::makeCertificate("codesigner", "int",
                           "basicConstraints=critical,CA:FALSE\n"
                           "keyUsage=critical,digitalSignature\n"
                           "extendedKeyUsage=critical,codeSigning\n"
                           "1.2.840.113635.100.6.1.29.2=ASN1:NULL\n");
  spec = good;
  spec.cmsSigner = "codesigner";
  CHECK(check(makeArchive(spec), trust, result, error) ==
        archive::XAR_SIGNATURE_UNTRUSTED);
  CHECK_CONTAINS(error, "untrusted signer of the CMS signature");
  spec.cmsSigner = "other-signer";
  spec.cmsIntermediate = "other-int";
  CHECK(check(makeArchive(spec), trust, result, error) ==
        archive::XAR_SIGNATURE_UNTRUSTED);
  CHECK_CONTAINS(error, "untrusted signer of the CMS signature");

  // A table without a checksum has nothing that the signature would sign.
  spec = good;
  spec.checksum = false;
  CHECK(check(makeArchive(spec), trust, result, error) ==
        archive::XAR_SIGNATURE_MISSING);
}

TEST("a CMS signature does not replace an RSA signature that fails") {
  harness::requireOpenSSL();
  makeLongPKI();
  makePKI("other-");
  Archive good = cmsOnlyArchive();
  good.signature = true;
  const std::string bytes = makeArchive(good);
  archive::XarTrust trust = makeTrust();
  trust.time = static_cast<int64_t>(time(nullptr));
  archive::XarSignatureResult result;
  std::string error;
  REQUIRE(check(bytes, trust, result, error) ==
          archive::XAR_SIGNATURE_VALID);
  CHECK(result.checkedRsa && result.checkedCms);

  // A byte of the RSA signature, which is before the member.
  std::string changed = bytes;
  changed[bytes.size() - CmsSlot - strlen(Content) - 100] ^= 1;
  CHECK(check(changed, trust, result, error) ==
        archive::XAR_SIGNATURE_INVALID);
  CHECK_CONTAINS(error, "the RSA signature does not match");

  Archive spec = good;
  spec.certificates.clear();
  CHECK(check(makeArchive(spec), trust, result, error) ==
        archive::XAR_SIGNATURE_INVALID);
  CHECK_CONTAINS(error, "the RSA signature lacks its position");

  // A valid RSA signature of a signer that is not trusted.
  spec.signer = "other-signer";
  spec.certificates = {"other-signer", "other-int", "other-root"};
  CHECK(check(makeArchive(spec), trust, result, error) ==
        archive::XAR_SIGNATURE_UNTRUSTED);
  CHECK_CONTAINS(error, "untrusted signer: ");
  CHECK(!result.checkedCms);

  spec = good;
  spec.style = "DSA";
  CHECK(check(makeArchive(spec), trust, result, error) ==
        archive::XAR_SIGNATURE_UNSUPPORTED);
}

namespace {

// The older kind of chain: no marker extensions, a signer with the purpose
// or a sub-purpose, and an intermediate with the purpose.
void makeLegacyPKI(const char *signerPurpose) {
  harness::makeCertificate("root", "", RootExt);
  harness::makeCertificate("int", "root",
                           "basicConstraints=critical,CA:TRUE\n"
                           "keyUsage=critical,digitalSignature,keyCertSign,"
                           "cRLSign\n"
                           "extendedKeyUsage=critical,"
                           "1.2.840.113635.100.4.1\n");
  harness::makeCertificate("signer", "int",
                           "basicConstraints=critical,CA:FALSE\n"
                           "keyUsage=critical,digitalSignature\n"
                           "extendedKeyUsage=critical," +
                               std::string(signerPurpose) + "\n");
}

archive::XarTrust makeLegacyTrust() {
  archive::XarTrust trust = makeTrust();
  const std::string pin =
      util::toHex(crypto::hash(crypto::SHA256, readCertificate("int").der));
  REQUIRE(trust.signers.size() == 4);

  for (size_t i = 2; i < trust.signers.size(); ++i)
    trust.signers[i].intermediateFingerprints = {pin};

  return trust;
}

} // unnamed namespace

TEST("software update signers without marker extensions") {
  harness::requireOpenSSL();
  archive::XarSignatureResult result;
  std::string error;

  // The built-in pins: the SHA-256 of the certificates in the packages of
  // Xcode 3.2.6 and of the Command Line Tools for Xcode 6.3 (the latter from
  // openssl dgst). The second one is for the purpose 100.4.1 only.
  const std::string ca2007 =
      "420a0c9f7c837835113a0e7f62e6fd5975912ab2200259a8ffae98c6d4a3b1a7";
  const std::string ca2011 =
      "ae4ba75765a2d91a9f866ee12ab153f8759bc1d129460e7db5ff45fc986f987a";
  const archive::XarTrust builtin = archive::getAppleSoftwareUpdateTrust(0);
  REQUIRE(builtin.signers.size() == 4);
  CHECK(builtin.signers[0].intermediateFingerprints.empty());
  CHECK(builtin.signers[1].intermediateFingerprints.empty());
  CHECK_EQ(builtin.signers[2].extendedKeyUsage, "1.2.840.113635.100.4.1.1");
  CHECK(builtin.signers[2].intermediateFingerprints ==
        std::vector<std::string>({ca2007}));
  CHECK_EQ(builtin.signers[3].extendedKeyUsage, "1.2.840.113635.100.4.1");
  CHECK(builtin.signers[3].intermediateFingerprints ==
        std::vector<std::string>({ca2007, ca2011}));

  for (const char *purpose :
       {"1.2.840.113635.100.4.1.1", "1.2.840.113635.100.4.1"}) {
    ut::Context context(purpose);
    makeLegacyPKI(purpose);
    CHECK(check(makeArchive(Archive()), makeLegacyTrust(), result, error) ==
          archive::XAR_SIGNATURE_VALID);
    CHECK_EQ(result.signer, "Test signer");

    // The intermediate is not the pinned one. The message names it, not
    // the marker that the signers since 2019 have.
    CHECK(check(makeArchive(Archive()), makeTrust(), result, error) ==
          archive::XAR_SIGNATURE_UNTRUSTED);
    CHECK_EQ(error, "untrusted signer: \"Test int\" is not a certificate "
                    "that is accepted as an intermediate (SHA-256 " +
                        util::toHex(crypto::hash(
                            crypto::SHA256, readCertificate("int").der)) +
                        ")");

    // A pinned intermediate still has to chain to the anchor.
    makePKI("other-");
    archive::XarTrust trust = makeLegacyTrust();
    trust.anchors = {util::toBytes(readTmp("other-root.der"))};
    CHECK(check(makeArchive(Archive()), trust, result, error) ==
          archive::XAR_SIGNATURE_UNTRUSTED);
    CHECK_CONTAINS(error, "no trusted issuer of \"Test int\"");
  }

  // A signer for another purpose.
  makeLegacyPKI("codeSigning");
  CHECK(check(makeArchive(Archive()), makeLegacyTrust(), result, error) ==
        archive::XAR_SIGNATURE_UNTRUSTED);
  CHECK_CONTAINS(error, "is not valid for the purpose");

  // An intermediate without the purpose of its signers' policy.
  makeLegacyPKI("1.2.840.113635.100.4.1.1");
  harness::makeCertificate("int", "root",
                           "basicConstraints=critical,CA:TRUE\n"
                           "keyUsage=critical,keyCertSign\n"
                           "extendedKeyUsage=codeSigning\n");
  harness::makeCertificate("signer", "int",
                           "basicConstraints=critical,CA:FALSE\n"
                           "keyUsage=critical,digitalSignature\n"
                           "extendedKeyUsage=critical,"
                           "1.2.840.113635.100.4.1.1\n");
  CHECK(check(makeArchive(Archive()), makeLegacyTrust(), result, error) ==
        archive::XAR_SIGNATURE_UNTRUSTED);
}

namespace {

// A signer of 'issuer' with the purpose 1.2.840.113635.100. + 'purpose' and,
// unless it is empty, the marker 1.2.840.113635.100.6.1. + 'marker'.
void makeUpdateSigner(const std::string &issuer, const std::string &purpose,
                      const std::string &marker) {
  harness::makeCertificate(
      "signer", issuer,
      "basicConstraints=critical,CA:FALSE\n"
      "keyUsage=critical,digitalSignature\n"
      "extendedKeyUsage=critical,1.2.840.113635.100." +
          purpose + "\n" +
          (marker.empty() ? std::string()
                          : "1.2.840.113635.100.6.1." + marker +
                                "=ASN1:NULL\n"));
}

} // unnamed namespace

TEST("the development update signer of 2019") {
  harness::requireOpenSSL();
  makePKI();
  makePKI("other-");
  // Another certificate with the name and the marker of the intermediate,
  // for the end of the test.
  const std::string sameName = readTmp("int.der");
  harness::makeCertificate("int", "root", IntermediateExt);
  archive::XarSignatureDetail detail;
  archive::XarSignatureResult result;
  std::string error;

  makeUpdateSigner("int", "4.1.1", "29.1");
  const std::string bytes = makeArchive(Archive());
  CHECK(inspect(bytes, makeTrust(), detail, error) ==
        archive::XAR_SIGNATURE_VALID);
  CHECK_EQ(error, "");
  CHECK_EQ(detail.policy, "software update (development)");
  CHECK(check(bytes, makeTrust("other-root"), result, error) ==
        archive::XAR_SIGNATURE_UNTRUSTED);
  CHECK_CONTAINS(error, "\"Test int\"");

  // The intermediate fits, so the message names what the signer lacks.
  const struct {
    const char *purpose, *marker, *error;
  } refused[] = {
      {"4.1.1", "29.2",
       "untrusted signer: the signer \"Test signer\" lacks the extension "
       "1.2.840.113635.100.6.1.29.1"},
      {"4.1", "29.1",
       "untrusted signer: the signer \"Test signer\" lacks the extension "
       "1.2.840.113635.100.6.1.29.2"},
      {"4.1.1", "",
       "untrusted signer: the signer \"Test signer\" lacks the extension "
       "1.2.840.113635.100.6.1.29.1"},
      {"4.1.2", "29.1",
       "untrusted signer: the signer \"Test signer\" is not valid for the "
       "purpose 1.2.840.113635.100.4.1"}};

  for (const auto &entry : refused) {
    ut::Context context(std::string(entry.purpose) + " " + entry.marker);
    makeUpdateSigner("int", entry.purpose, entry.marker);
    CHECK(check(makeArchive(Archive()), makeTrust(), result, error) ==
          archive::XAR_SIGNATURE_UNTRUSTED);
    CHECK_EQ(error, entry.error);
  }

  // An intermediate without the marker, or without the purpose. The marker
  // of the signer is of no use with a pin for the purpose 100.4.1 only.
  const std::string ca = "basicConstraints=critical,CA:TRUE\n"
                         "keyUsage=critical,keyCertSign,cRLSign\n";
  harness::makeCertificate(
      "int", "root", ca + "extendedKeyUsage=1.2.840.113635.100.4.1\n");
  makeUpdateSigner("int", "4.1.1", "29.1");
  archive::XarTrust trust = makeTrust();
  CHECK(check(makeArchive(Archive()), trust, result, error) ==
        archive::XAR_SIGNATURE_UNTRUSTED);
  CHECK_EQ(error, "untrusted signer: \"Test int\" lacks the extension "
                  "1.2.840.113635.100.6.2.19");
  trust.signers[3].intermediateFingerprints.push_back(
      util::toHex(crypto::hash(crypto::SHA256, readCertificate("int").der)));
  CHECK(check(makeArchive(Archive()), trust, result, error) ==
        archive::XAR_SIGNATURE_UNTRUSTED);

  // A marked certificate that has only the name of the issuer does not
  // help, and does not change the message.
  makeUpdateSigner("int", "4.1.1", "");
  REQUIRE(ut::writeFile(ut::tmpDir() + "/same-name.der", sameName));
  Archive spec;
  spec.certificates = {"signer", "same-name", "int", "root"};
  CHECK(check(makeArchive(spec), makeTrust(), result, error) ==
        archive::XAR_SIGNATURE_UNTRUSTED);
  CHECK_CONTAINS(error, "\"Test int\" is not a certificate that is accepted");

  harness::makeCertificate("int", "root",
                           ca + "extendedKeyUsage=codeSigning\n"
                                "1.2.840.113635.100.6.2.19=ASN1:NULL\n");
  makeUpdateSigner("int", "4.1.1", "29.1");
  CHECK(check(makeArchive(Archive()), makeTrust(), result, error) ==
        archive::XAR_SIGNATURE_UNTRUSTED);
  CHECK_EQ(error, "untrusted signer: \"Test int\" is not valid for the "
                  "purpose 1.2.840.113635.100.4.1");
}

namespace {

const char *const InstallerIntermediateExt =
    "basicConstraints=critical,CA:TRUE\n"
    "keyUsage=critical,keyCertSign,cRLSign\n"
    "1.2.840.113635.100.6.2.6=ASN1:NULL\n";
const char *const InstallerSignerExt =
    "basicConstraints=critical,CA:FALSE\n"
    "keyUsage=critical,digitalSignature\n"
    "extendedKeyUsage=critical,1.2.840.113635.100.4.13\n"
    "subjectKeyIdentifier=hash\n"
    "1.2.840.113635.100.6.1.14=ASN1:NULL\n";

// A PKI with an installer signer, shaped like Apple's Developer ID
// Installer certificates (the extended key usage is an assumption, see
// xar-signature.cpp), next to that of makePKI().
void makeInstallerPKI() {
  makePKI();
  harness::makeCertificate("iint", "root", InstallerIntermediateExt);
  harness::makeCertificate("isigner", "iint", InstallerSignerExt);
}

Archive installerArchive() {
  Archive spec;
  spec.signer = "isigner";
  spec.cmsSigner = "isigner";
  spec.cmsIntermediate = "iint";
  spec.certificates = {"isigner", "iint", "root"};
  return spec;
}

archive::XarTrust makeInstallerTrust(bool withRoot = true) {
  std::vector<util::Bytes> roots;

  if (withRoot)
    roots.push_back(util::toBytes(readTmp("root.der")));

  archive::XarTrust trust = archive::getInstallerTrust(0, roots);
  x509::Certificate signer;
  std::string error;
  REQUIRE(x509::parseCertificate(util::toBytes(readTmp("isigner.der")),
                                 signer, error));
  trust.time = signer.notBefore + 60;
  return trust;
}

} // unnamed namespace

TEST("an installer signer is trusted by the installer policies only") {
  harness::requireOpenSSL();
  makeInstallerPKI();
  archive::XarSignatureDetail detail;
  std::string error;
  Archive spec = installerArchive();
  spec.cms = true;
  spec.packageCms = true;
  const std::string bytes = makeArchive(spec);

  const archive::XarSignatureStatus status =
      inspect(bytes, makeInstallerTrust(), detail, error);
  CHECK_EQ(error, "");
  REQUIRE(status == archive::XAR_SIGNATURE_VALID);
  CHECK_EQ(detail.policy, "Developer ID Installer");
  CHECK(detail.rsaValid && detail.hasCms && detail.cmsValid);
  CHECK_EQ(detail.timestamp, 0);
  REQUIRE(detail.path.size() == 3u);
  CHECK_EQ(detail.path[0].commonName, "Test isigner");
  CHECK_EQ(detail.chain.size(), 3u);
  CHECK_EQ(detail.certificates.size(), 3u);
  CHECK_EQ(detail.result.signer, "Test isigner");
  CHECK(detail.result.checkedCms);

  // The software update policy does not accept an installer signer, also
  // with the root of the installer PKI as its anchor.
  archive::XarSignatureResult result;
  CHECK(check(bytes, makeTrust(), result, error) ==
        archive::XAR_SIGNATURE_UNTRUSTED);

  // The installer policies do not accept a software update signer.
  CHECK(check(makeArchive(Archive()), makeInstallerTrust(), result, error) ==
        archive::XAR_SIGNATURE_UNTRUSTED);
}

TEST("the rule of Apple's pkgutil without a time-stamp") {
  harness::requireOpenSSL();
  makeInstallerPKI();
  harness::makeCertificate("iroot", "", RootExt, "7300");
  harness::makeCertificate("iint", "iroot", InstallerIntermediateExt, "7300");
  harness::makeCertificate("isigner", "iint", InstallerSignerExt);
  harness::makeCertificate("shortint", "iroot", InstallerIntermediateExt,
                           "10");
  harness::makeCertificate("late", "shortint", InstallerSignerExt);
  const int64_t day = 86400;
  const int64_t begin = readCertificate("isigner").notBefore;
  const int64_t end = readCertificate("isigner").notAfter;
  const int64_t shortEnd = readCertificate("shortint").notAfter;
  const int64_t valid = begin + day, before = begin - day, after = end + day;

  enum Kind { CMS, BOTH, RSA };
  enum Expected { VALID, EXPIRED, UNTRUSTED };

  // The comments have the status of Apple's pkgutil on macOS 26 where it is
  // another one.
  const struct {
    const char *signer, *intermediate;
    Kind kind;
    int64_t now, signingTime;
    Expected expected;
  } cases[] = {
      {"isigner", "iint", CMS, valid, valid, VALID},
      {"isigner", "iint", BOTH, valid, valid, VALID},
      {"isigner", "iint", RSA, valid, 0, VALID},
      // The signature claims a time before the validity.
      {"isigner", "iint", CMS, valid, before, UNTRUSTED},
      {"isigner", "iint", BOTH, valid, before, UNTRUSTED},
      // Expired since. Alone, a CMS signature does not vouch for its time.
      {"isigner", "iint", CMS, after, valid, EXPIRED}, // trusted
      {"isigner", "iint", BOTH, after, valid, VALID},
      {"isigner", "iint", RSA, after, 0, EXPIRED},
      {"late", "shortint", CMS, shortEnd + day, valid, EXPIRED}, // trusted
      {"late", "shortint", BOTH, shortEnd + day, valid, VALID},
      {"late", "shortint", RSA, shortEnd + day, 0, EXPIRED},
      // Signed after the end of the validity.
      {"isigner", "iint", CMS, after + day, after, EXPIRED},
      {"isigner", "iint", BOTH, after + day, after, EXPIRED},
      {"late", "shortint", BOTH, valid, shortEnd + day, EXPIRED},
      // Not valid yet, also if the signature claims a later time.
      {"isigner", "iint", CMS, before, before, UNTRUSTED},
      {"isigner", "iint", CMS, before, valid, UNTRUSTED},  // trusted
      {"isigner", "iint", BOTH, before, valid, UNTRUSTED}, // trusted
      {"isigner", "iint", RSA, before, 0, UNTRUSTED},
  };

  size_t number = 0;

  for (const auto &entry : cases) {
    ut::Context context("case " + std::to_string(number++));
    Archive spec;
    spec.signer = entry.signer;
    spec.cmsSigner = entry.signer;
    spec.cmsIntermediate = entry.intermediate;
    spec.certificates = {entry.signer, entry.intermediate, "iroot"};
    spec.signature = entry.kind != CMS;
    spec.cms = entry.kind != RSA;
    spec.packageCms = true;
    spec.signingTime = entry.signingTime;
    const std::string bytes = makeArchive(spec);
    archive::XarTrust trust = archive::getInstallerTrust(
        entry.now, {util::toBytes(readTmp("iroot.der"))});
    trust.allowExpired = false;
    trust.cmsNeedsTimestamp = false;
    archive::XarSignatureDetail detail;
    std::string error;
    const archive::XarSignatureStatus status =
        inspect(bytes, trust, detail, error);
    CHECK_EQ(static_cast<int>(status),
             static_cast<int>(entry.expected == VALID
                                  ? archive::XAR_SIGNATURE_VALID
                                  : archive::XAR_SIGNATURE_UNTRUSTED));
    CHECK_EQ(detail.expired, entry.expected == EXPIRED);
    CHECK_EQ(detail.path.size(), entry.expected == UNTRUSTED ? 0u : 3u);

    if (entry.expected == EXPIRED)
      CHECK_CONTAINS(error, "has expired");

    // Each of the two rules is needed for what it allows.
    trust.cmsNeedsTimestamp = true;

    if (entry.kind == CMS) {
      CHECK(inspect(bytes, trust, detail, error) ==
            archive::XAR_SIGNATURE_UNTRUSTED);
      CHECK_CONTAINS(error, "needs a time-stamp");
      CHECK(!detail.expired);
    }

    // An expired signer under a root that is no anchor is not trusted, and
    // not only expired.
    trust.cmsNeedsTimestamp = false;
    trust.anchors.pop_back();
    CHECK(inspect(bytes, trust, detail, error) ==
          archive::XAR_SIGNATURE_UNTRUSTED);
    CHECK(!detail.expired);
  }

  // The RSA signature of another signer gets no time from the CMS signature.
  harness::makeCertificate("isigner2", "iint", InstallerSignerExt);
  Archive spec = installerArchive();
  spec.certificates = {"isigner", "iint", "iroot"};
  spec.cms = true;
  spec.packageCms = true;
  spec.cmsSigner = "isigner2";
  spec.signingTime = valid;
  archive::XarTrust trust = archive::getInstallerTrust(
      after, {util::toBytes(readTmp("iroot.der"))});
  trust.allowExpired = false;
  archive::XarSignatureDetail detail;
  std::string error;
  CHECK(inspect(makeArchive(spec), trust, detail, error) ==
        archive::XAR_SIGNATURE_UNTRUSTED);
  CHECK(detail.expired);
  CHECK_CONTAINS(error, "untrusted signer: \"Test isigner\" has expired");
  trust.time = valid;
  CHECK(inspect(makeArchive(spec), trust, detail, error) ==
        archive::XAR_SIGNATURE_VALID);
}

TEST("an untrusted signature can still be inspected") {
  harness::requireOpenSSL();
  makeInstallerPKI();
  archive::XarSignatureDetail detail;
  std::string error;
  const std::string bytes = makeArchive(installerArchive());

  // The root is not an anchor: valid RSA signature, untrusted signer.
  CHECK(inspect(bytes, makeInstallerTrust(false), detail, error) ==
        archive::XAR_SIGNATURE_UNTRUSTED);
  CHECK(detail.rsaValid);
  CHECK(detail.path.empty());
  CHECK_EQ(detail.chain.size(), 3u);
  CHECK_EQ(detail.chain.back().commonName, "Test root");
  CHECK(detail.policy.empty());

  // A damaged signature is invalid, and what was read is still there.
  std::string changed = bytes;
  changed[changed.size() - strlen(Content) - 256 + 100] ^= 1;
  CHECK(inspect(changed, makeInstallerTrust(), detail, error) ==
        archive::XAR_SIGNATURE_INVALID);
  CHECK(!detail.rsaValid);
  CHECK_EQ(detail.certificates.size(), 3u);

  // No signature at all.
  Archive bare;
  bare.signature = false;
  CHECK(inspect(makeArchive(bare), makeInstallerTrust(), detail,
                error) == archive::XAR_SIGNATURE_MISSING);
  CHECK(!detail.hasSignatures);
}

TEST("supplemental intermediates help build a path and are never anchors") {
  harness::requireOpenSSL();
  makeInstallerPKI();
  archive::XarSignatureDetail detail;
  std::string error;
  Archive spec = installerArchive();
  spec.certificates = {"isigner"};
  const std::string bytes = makeArchive(spec);

  // The archive has only the signer: without the intermediate there is no
  // path to the root.
  CHECK(inspect(bytes, makeInstallerTrust(), detail, error) ==
        archive::XAR_SIGNATURE_UNTRUSTED);

  archive::XarTrust trust = makeInstallerTrust();
  trust.intermediates.push_back(util::toBytes(readTmp("iint.der")));
  REQUIRE(inspect(bytes, trust, detail, error) ==
          archive::XAR_SIGNATURE_VALID);
  CHECK_EQ(detail.path.size(), 3u);

  // An intermediate without its root stays untrusted: it is not an anchor.
  trust = makeInstallerTrust(false);
  trust.intermediates.push_back(util::toBytes(readTmp("iint.der")));
  CHECK(inspect(bytes, trust, detail, error) ==
        archive::XAR_SIGNATURE_UNTRUSTED);
  CHECK(trust.anchors == makeInstallerTrust(false).anchors);
}

TEST("the listed chain has the issuer that signed, not only its name") {
  harness::requireOpenSSL();
  makeInstallerPKI();
  // The intermediate renewed with another key: the same name, and listed
  // after the one that signed the signer.
  REQUIRE(ut::writeFile(ut::tmpDir() + "/iint-old.der",
                        readTmp("iint.der")));
  harness::makeCertificate("iint", "root", InstallerIntermediateExt);
  Archive spec = installerArchive();
  spec.certificates = {"isigner", "iint-old", "iint", "root"};
  archive::XarSignatureDetail detail;
  std::string error;
  CHECK(inspect(makeArchive(spec), makeInstallerTrust(), detail, error) ==
        archive::XAR_SIGNATURE_VALID);
  REQUIRE(detail.chain.size() == 3u);
  CHECK_EQ(util::toString(detail.chain[1].der), readTmp("iint-old.der"));
}

TEST("the CMS signature without signed attributes of old packages") {
  harness::requireOpenSSL();
  makePKI();
  harness::makeCertificate("second", "int", SignerExt);
  Archive spec;
  spec.cms = true;
  spec.directCms = true;
  spec.cmsDigest = "sha1";
  const std::string bytes = makeArchive(spec);
  archive::XarTrust trust = makeTrust();
  archive::XarSignatureResult result;
  std::string error;

  CHECK(check(bytes, trust, result, error) == archive::XAR_SIGNATURE_INVALID);
  CHECK_CONTAINS(error, "invalid signed attributes");

  trust.oldPackageForms = true;
  CHECK(check(bytes, trust, result, error) == archive::XAR_SIGNATURE_VALID);
  CHECK(result.checkedRsa && result.checkedCms);

  // A byte of the CMS signature value, and one of the RSA signature.
  std::string changed = bytes;
  changed[changed.find_last_not_of('\0')] ^= 1;
  CHECK(check(changed, trust, result, error) ==
        archive::XAR_SIGNATURE_INVALID);
  changed = bytes;
  changed[changed.find(Content) - 1] ^= 1;
  CHECK(check(changed, trust, result, error) ==
        archive::XAR_SIGNATURE_INVALID);
  CHECK_CONTAINS(error, "the RSA signature does not match");

  Archive other = spec;
  other.cmsDigest = "sha256";
  CHECK(check(makeArchive(other), trust, result, error) ==
        archive::XAR_SIGNATURE_INVALID);

  other = spec;
  other.signature = false;
  CHECK(check(makeArchive(other), trust, result, error) ==
        archive::XAR_SIGNATURE_INVALID);

  other = spec;
  other.cmsSigner = "second";
  CHECK(check(makeArchive(other), trust, result, error) ==
        archive::XAR_SIGNATURE_INVALID);
  CHECK_CONTAINS(error, "not of the signer of the RSA signature");
}

TEST("the RSA signature over the SHA-1 of the table digest of old packages") {
  harness::requireOpenSSL();
  makePKI();
  harness::makeCertificate("second", "int", SignerExt);
  Archive spec;
  spec.cms = true;
  spec.directCms = true;
  spec.cmsDigest = "sha1";
  spec.oldRsa = true;
  const std::string bytes = makeArchive(spec);
  archive::XarTrust trust = makeTrust();
  archive::XarSignatureResult result;
  std::string error;

  CHECK(check(bytes, trust, result, error) == archive::XAR_SIGNATURE_INVALID);
  CHECK_CONTAINS(error, "the RSA signature does not match");

  trust.oldPackageForms = true;
  CHECK(check(bytes, trust, result, error) == archive::XAR_SIGNATURE_VALID);
  CHECK(result.checkedRsa && result.checkedCms);

  std::string changed = bytes;
  changed[changed.find(Content) - 1] ^= 1;
  CHECK(check(changed, trust, result, error) ==
        archive::XAR_SIGNATURE_INVALID);
  changed = bytes;
  changed[changed.find_last_not_of('\0')] ^= 1;
  CHECK(check(changed, trust, result, error) ==
        archive::XAR_SIGNATURE_INVALID);

  // Without the CMS signature, with signed attributes, and with another
  // signer of the CMS signature.
  Archive other = spec;
  other.cms = false;
  CHECK(check(makeArchive(other), trust, result, error) ==
        archive::XAR_SIGNATURE_INVALID);
  other = spec;
  other.directCms = false;
  CHECK(check(makeArchive(other), trust, result, error) ==
        archive::XAR_SIGNATURE_INVALID);
  other = spec;
  other.cmsSigner = "second";
  CHECK(check(makeArchive(other), trust, result, error) ==
        archive::XAR_SIGNATURE_INVALID);

  // A CMS signature without signed attributes only with a SHA-1 table
  // digest.
  other = spec;
  other.sha256Table = true;
  other.oldRsa = false;
  CHECK(check(makeArchive(other), trust, result, error) ==
        archive::XAR_SIGNATURE_INVALID);
  CHECK_CONTAINS(error, "invalid signed attributes");
  other.directCms = false;
  CHECK(check(makeArchive(other), trust, result, error) ==
        archive::XAR_SIGNATURE_VALID);
}

TEST("time-stamps of other services are trusted only where listed") {
  harness::requireOpenSSL();
  makeLongPKI();
  harness::makeCertificate("svc-root", "", RootExt);
  harness::makeCertificate("svc-int", "svc-root", IntermediateExt);
  harness::makeCertificate("svc-signer", "svc-int", SignerExt);
  Archive spec;
  spec.cms = true;
  spec.tsa = harness::makeAppleTSA("svc", "svc-root",
                                   "extendedKeyUsage=timeStamping\n");
  const std::string bytes = makeArchive(spec);
  archive::XarTrust trust = makeTrust();
  trust.time = static_cast<int64_t>(time(nullptr));
  archive::XarSignatureResult result;
  std::string error;

  CHECK(check(bytes, trust, result, error) ==
        archive::XAR_SIGNATURE_UNTRUSTED);
  CHECK_CONTAINS(error, "untrusted time-stamp authority");

  archive::XarTimestampService service;
  service.anchors.push_back(util::toBytes(readTmp("svc-root.der")));
  service.policy.extendedKeyUsage = "1.3.6.1.5.5.7.3.8";
  service.policy.intermediatesNeedPurpose = true;
  trust.otherTimestamps.push_back(service);
  CHECK(check(bytes, trust, result, error) == archive::XAR_SIGNATURE_VALID);

  // The chain of the authority is checked at the time of the token, not at
  // that of the check: after the end of the service's root, it still passes.
  const int64_t now = trust.time;
  trust.time = 2224000000; // 2040, after the 3650 days of the root
  CHECK(check(bytes, trust, result, error) == archive::XAR_SIGNATURE_VALID);
  trust.time = now;

  // The root of the service is no anchor for a signer.
  Archive signedBy = spec;
  signedBy.signer = signedBy.cmsSigner = "svc-signer";
  signedBy.cmsIntermediate = "svc-int";
  signedBy.certificates = {"svc-signer", "svc-int", "svc-root"};
  CHECK(check(makeArchive(signedBy), trust, result, error) ==
        archive::XAR_SIGNATURE_UNTRUSTED);
  CHECK_CONTAINS(error, "untrusted signer");

  // An intermediate without the purpose of time-stamping.
  spec.tsa = harness::makeAppleTSA("plain", "svc-root", "");
  CHECK(check(makeArchive(spec), trust, result, error) ==
        archive::XAR_SIGNATURE_UNTRUSTED);

  // The chain of the authority must be valid at the time of the token, which
  // the test authority makes now. The root is not in the token, so only the
  // check of the chain sees its dates.
  if (!hasNotBefore())
    SKIP("openssl req has no -not_before");

  for (bool past : {true, false}) {
    ut::Context context(past ? "expired" : "not valid yet");
    const std::string root = past ? "old-root" : "new-root";
    harness::makeCertificate(
        root, "", RootExt, "3650",
        {"-not_before", past ? "20200101000000Z" : "20400101000000Z",
         "-not_after", past ? "20210101000000Z" : "20410101000000Z"});
    spec.tsa = harness::makeAppleTSA(past ? "oldtsa" : "newtsa", root,
                                     "extendedKeyUsage=timeStamping\n");
    trust.otherTimestamps.front().anchors = {
        util::toBytes(readTmp(root + ".der"))};
    // Checked at a time at which the root is valid, where there is one after
    // the token.
    trust.time = past ? now : 2224000000; // 2040
    CHECK(check(makeArchive(spec), trust, result, error) ==
          archive::XAR_SIGNATURE_UNTRUSTED);
    CHECK_CONTAINS(error, "untrusted time-stamp authority");
  }
}
