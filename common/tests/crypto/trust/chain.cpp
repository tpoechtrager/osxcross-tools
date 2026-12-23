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

#include "common/crypto/trust/chain.h"

#include "common/base/util/bytes.h"
#include "common/crypto/crypto.h"

#include "common/tests/harness/certificates.h"
#include "common/tests/harness/openssl.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

// A synthetic PKI made with the openssl tool, shaped like the chain of
// Apple's software update signatures of XAR archives: a root, an
// intermediate with the extension 1.2.840.113635.100.6.2.19 and the
// extended key usage 1.2.840.113635.100.4.1, and a signer with that
// extended key usage and the extension 1.2.840.113635.100.6.1.29.2.

namespace {

const char *const PurposeOID = "1.2.840.113635.100.4.1";
const char *const SignerOID = "1.2.840.113635.100.6.1.29.2";
const char *const IntermediateOID = "1.2.840.113635.100.6.2.19";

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
    "1.2.840.113635.100.6.1.29.2=ASN1:NULL\n";

x509::Certificate parse(const std::string &der) {
  x509::Certificate certificate;
  std::string error;
  REQUIRE(x509::parseCertificate(util::toBytes(der), certificate, error));
  return certificate;
}

x509::Certificate readCertificate(const std::string &pem) {
  const std::string out = ut::tmpDir() + "/out.der";
  harness::runOpenSSL({"x509", "-in", pem, "-outform", "DER", "-out", out});
  std::string data;
  REQUIRE(ut::readFile(out, data));
  return parse(data);
}

x509::Certificate makeCertificate(
    const std::string &name, const std::string &issuer, const std::string &ext,
    const std::string &days = "3650",
    const std::vector<std::string> &options = std::vector<std::string>()) {
  return parse(harness::makeCertificate(name, issuer, ext, days, options));
}

struct PKI {
  x509::Certificate root, intermediate, signer;
};

PKI makePKI() {
  PKI pki;
  pki.root = makeCertificate("root", "", RootExt);
  pki.intermediate = makeCertificate("int", "root", IntermediateExt);
  pki.signer = makeCertificate("signer", "int", SignerExt);
  return pki;
}

trust::Policy makePolicy(const PKI &pki) {
  trust::Policy policy;
  policy.time = pki.signer.notBefore + 60;
  policy.extendedKeyUsage = PurposeOID;
  policy.signerExtensions = {SignerOID};
  policy.intermediateExtensions = {IntermediateOID};
  return policy;
}

bool verify(const x509::Certificate &signer,
            const std::vector<x509::Certificate> &untrusted,
            const x509::Certificate &anchor, const trust::Policy &policy,
            std::string &error) {
  std::vector<x509::Certificate> path;
  return trust::verifyChain(signer, untrusted, {anchor.der}, policy, path,
                            error);
}

} // unnamed namespace

TEST("the constraints and key usages of certificates") {
  harness::requireOpenSSL();
  const PKI pki = makePKI();

  CHECK(pki.root.hasBasicConstraints);
  CHECK(pki.root.isCA);
  CHECK_EQ(pki.root.pathLength, -1);
  // keyCertSign (5) and cRLSign (6).
  CHECK_EQ(pki.root.keyUsage, 0x60);
  CHECK(pki.signer.hasBasicConstraints);
  CHECK(!pki.signer.isCA);
  CHECK(pki.signer.hasKeyUsage);
  CHECK_EQ(pki.signer.keyUsage, x509::KeyUsageDigitalSignature);
  CHECK(pki.signer.criticalExtensions ==
        (std::set<std::string>{"2.5.29.15", "2.5.29.19", "2.5.29.37"}));
  CHECK(pki.intermediate.criticalExtensions ==
        (std::set<std::string>{"2.5.29.15", "2.5.29.19"}));
  CHECK(!pki.signer.hasDuplicateExtension);

  const x509::Certificate limited = makeCertificate(
      "limited", "", "basicConstraints=critical,CA:TRUE,pathlen:0\n");
  CHECK(limited.isCA);
  CHECK_EQ(limited.pathLength, 0);
  CHECK(!limited.hasKeyUsage);
}

TEST("a chain to the anchor passes") {
  harness::requireOpenSSL();
  const PKI pki = makePKI();
  const trust::Policy policy = makePolicy(pki);
  std::vector<x509::Certificate> path;
  std::string error;

  // The archive's certificates in any order, with a copy of the root.
  REQUIRE(trust::verifyChain(pki.signer, {pki.root, pki.intermediate},
                             {pki.root.der}, policy, path, error));
  REQUIRE(path.size() == 3);
  CHECK(path[0].der == pki.signer.der);
  CHECK(path[1].der == pki.intermediate.der);
  CHECK(path[2].der == pki.root.der);
  CHECK(verify(pki.signer, {pki.intermediate}, pki.root, policy, error));
}

TEST("the hash algorithms of certificate signatures") {
  harness::requireOpenSSL();
  const x509::Certificate root = makeCertificate("root", "", RootExt);

  for (const char *hash : {"-sha1", "-sha256", "-sha384", "-sha512"}) {
    ut::Context context(hash);
    const x509::Certificate signer =
        makeCertificate("signer", "root", SignerExt, "3650", {hash});
    std::string error;
    CHECK(x509::isSignedBy(signer, root, error));
    CHECK(!x509::isSignedBy(root, signer, error));
  }
}

TEST("chains that do not reach the anchor") {
  harness::requireOpenSSL();
  const PKI pki = makePKI();
  const trust::Policy policy = makePolicy(pki);
  std::string error;

  CHECK(!verify(pki.signer, {pki.root}, pki.root, policy, error));
  CHECK_CONTAINS(error, "no trusted issuer of \"Test signer\"");

  // Another root with the same name and its own key: the archive's copy
  // is not trusted, and the anchor did not sign the intermediate.
  const PKI other = makePKI();
  CHECK(!verify(pki.signer, {pki.intermediate, pki.root}, other.root, policy,
                error));
  CHECK(!verify(other.signer, {other.intermediate, other.root}, pki.root,
                policy, error));
  CHECK_CONTAINS(error, "is not signed by");

  // The signer as its own anchor.
  std::vector<x509::Certificate> path;
  CHECK(!trust::verifyChain(pki.signer, {}, {pki.signer.der}, policy, path,
                            error));
}

TEST("the purpose and the marker extensions") {
  harness::requireOpenSSL();
  const PKI pki = makePKI();
  trust::Policy policy = makePolicy(pki);
  std::string error;

  const x509::Certificate codeSigning = makeCertificate(
      "codesigning", "int",
      "basicConstraints=critical,CA:FALSE\n"
      "keyUsage=critical,digitalSignature\n"
      "extendedKeyUsage=critical,codeSigning\n"
      "1.2.840.113635.100.6.1.29.2=ASN1:NULL\n");
  CHECK(!verify(codeSigning, {pki.intermediate}, pki.root, policy, error));
  CHECK_CONTAINS(error, "is not valid for the purpose " +
                            std::string(PurposeOID));

  const x509::Certificate unmarked = makeCertificate(
      "unmarked", "int",
      "basicConstraints=critical,CA:FALSE\n"
      "keyUsage=critical,digitalSignature\n"
      "extendedKeyUsage=critical,1.2.840.113635.100.4.1\n");
  CHECK(!verify(unmarked, {pki.intermediate}, pki.root, policy, error));
  CHECK_CONTAINS(error, "lacks the extension " + std::string(SignerOID));

  const x509::Certificate noSignature = makeCertificate(
      "nosignature", "int",
      "basicConstraints=critical,CA:FALSE\n"
      "keyUsage=critical,keyEncipherment\n"
      "extendedKeyUsage=critical,1.2.840.113635.100.4.1\n"
      "1.2.840.113635.100.6.1.29.2=ASN1:NULL\n");
  CHECK(!verify(noSignature, {pki.intermediate}, pki.root, policy, error));
  CHECK_CONTAINS(error, "may not make digital signatures");

  // An intermediate for another purpose and one without the marker.
  makeCertificate("otherint", "root",
                  "basicConstraints=critical,CA:TRUE\n"
                  "keyUsage=critical,keyCertSign\n"
                  "extendedKeyUsage=codeSigning\n"
                  "1.2.840.113635.100.6.2.19=ASN1:NULL\n");
  const x509::Certificate otherSigner =
      makeCertificate("othersigner", "otherint", SignerExt);
  const x509::Certificate otherIntermediate =
      readCertificate(ut::tmpDir() + "/otherint.pem");
  CHECK(!verify(otherSigner, {otherIntermediate}, pki.root, policy, error));
  CHECK_CONTAINS(error, "is not valid for the purpose");

  policy.intermediateExtensions = {"1.2.3.4"};
  CHECK(!verify(pki.signer, {pki.intermediate}, pki.root, policy, error));
  CHECK_CONTAINS(error, "lacks the extension 1.2.3.4");

  // Without a required purpose, any signer passes the other checks.
  policy = makePolicy(pki);
  policy.extendedKeyUsage.clear();
  CHECK(verify(codeSigning, {pki.intermediate}, pki.root, policy, error));
}

TEST("the validity periods") {
  harness::requireOpenSSL();
  const PKI pki = makePKI();
  trust::Policy policy = makePolicy(pki);
  std::string error;

  policy.time = pki.signer.notAfter + 1;
  CHECK(!verify(pki.signer, {pki.intermediate}, pki.root, policy, error));
  CHECK_CONTAINS(error, "\"Test signer\" has expired");

  policy.time = pki.signer.notBefore - 1;
  CHECK(!verify(pki.signer, {pki.intermediate}, pki.root, policy, error));
  CHECK_CONTAINS(error, "is not valid yet");

  // An intermediate that expires before the signer.
  makeCertificate("shortint", "root", IntermediateExt, "1");
  const x509::Certificate shortIntermediate =
      readCertificate(ut::tmpDir() + "/shortint.pem");
  const x509::Certificate signer =
      makeCertificate("shortsigner", "shortint", SignerExt);
  policy.time = shortIntermediate.notAfter + 1;
  REQUIRE(policy.time < signer.notAfter);
  CHECK(!verify(signer, {shortIntermediate}, pki.root, policy, error));
  CHECK_CONTAINS(error, "\"Test shortint\" has expired");
}

TEST("issuers that may not issue the signer") {
  harness::requireOpenSSL();
  const PKI pki = makePKI();
  const trust::Policy policy = makePolicy(pki);
  std::string error;

  makeCertificate("notca", "root",
                  "basicConstraints=critical,CA:FALSE\n"
                  "1.2.840.113635.100.6.2.19=ASN1:NULL\n");
  const x509::Certificate notCA = readCertificate(ut::tmpDir() + "/notca.pem");
  CHECK(!verify(makeCertificate("notcasigner", "notca", SignerExt), {notCA},
                pki.root, policy, error));
  CHECK_CONTAINS(error, "\"Test notca\" is not a certification authority");

  makeCertificate("nocertsign", "root",
                  "basicConstraints=critical,CA:TRUE\n"
                  "keyUsage=critical,digitalSignature\n"
                  "1.2.840.113635.100.6.2.19=ASN1:NULL\n");
  CHECK(!verify(makeCertificate("ncsigner", "nocertsign", SignerExt),
                {readCertificate(ut::tmpDir() + "/nocertsign.pem")},
                pki.root, policy, error));
  CHECK_CONTAINS(error, "may not sign certificates");

  // pathlen:0 on the root forbids the intermediate.
  makeCertificate("plroot", "",
                  "basicConstraints=critical,CA:TRUE,pathlen:0\n"
                  "keyUsage=critical,keyCertSign\n");
  makeCertificate("plint", "plroot", IntermediateExt);
  CHECK(!verify(makeCertificate("plsigner", "plint", SignerExt),
                {readCertificate(ut::tmpDir() + "/plint.pem")},
                readCertificate(ut::tmpDir() + "/plroot.pem"), policy,
                error));
  CHECK_CONTAINS(error, "allows a shorter path");
}

TEST("unknown critical extensions") {
  harness::requireOpenSSL();
  const PKI pki = makePKI();
  trust::Policy policy = makePolicy(pki);
  std::string error;

  const x509::Certificate signer = makeCertificate(
      "critical", "int",
      std::string(SignerExt) + "1.2.3.4=critical,ASN1:NULL\n");
  CHECK(!verify(signer, {pki.intermediate}, pki.root, policy, error));
  CHECK_CONTAINS(error, "unsupported critical extension 1.2.3.4");

  // A critical marker that the caller checks.
  const x509::Certificate marked = makeCertificate(
      "criticalmarker", "int",
      "basicConstraints=critical,CA:FALSE\n"
      "keyUsage=critical,digitalSignature\n"
      "extendedKeyUsage=critical,1.2.840.113635.100.4.1\n"
      "1.2.840.113635.100.6.1.29.2=critical,ASN1:NULL\n");
  CHECK(verify(marked, {pki.intermediate}, pki.root, policy, error));
}

TEST("an invalid anchor") {
  harness::requireOpenSSL();
  const PKI pki = makePKI();
  std::vector<x509::Certificate> path;
  std::string error;

  CHECK(!trust::verifyChain(pki.signer, {pki.intermediate},
                            {util::Bytes{0x30, 0x00}}, makePolicy(pki), path,
                            error));
  CHECK_CONTAINS(error, "invalid trust anchor");
}

TEST("expired certificates with allowExpired") {
  harness::requireOpenSSL();
  // A root that outlives the others.
  const x509::Certificate root = makeCertificate("longroot", "", RootExt,
                                                 "9000");
  const x509::Certificate intermediate =
      makeCertificate("longint", "longroot", IntermediateExt);
  const x509::Certificate signer =
      makeCertificate("longsigner", "longint", SignerExt);
  trust::Policy policy;
  policy.time = signer.notBefore + 60;
  policy.extendedKeyUsage = PurposeOID;
  policy.signerExtensions = {SignerOID};
  policy.intermediateExtensions = {IntermediateOID};
  std::string error;

  policy.time = signer.notAfter + 86400;
  CHECK(!verify(signer, {intermediate}, root, policy, error));
  CHECK_CONTAINS(error, "has expired");
  policy.allowExpired = true;
  CHECK(verify(signer, {intermediate}, root, policy, error));

  // The anchor must be valid, and a certificate not yet valid still fails.
  policy.time = root.notAfter + 1;
  CHECK(!verify(signer, {intermediate}, root, policy, error));
  CHECK_CONTAINS(error, "\"Test longroot\" has expired");
  policy.time = signer.notBefore - 1;
  CHECK(!verify(signer, {intermediate}, root, policy, error));
  CHECK_CONTAINS(error, "is not valid yet");

  // The other checks stay.
  policy.time = signer.notAfter + 86400;
  policy.extendedKeyUsage = "1.2.3.4";
  CHECK(!verify(signer, {intermediate}, root, policy, error));
  CHECK_CONTAINS(error, "is not valid for the purpose 1.2.3.4");

  // A signer issued after its intermediate had expired.
  if (!harness::isOpenSSL3() ||
      harness::runOpenSSL({"req", "-help"}).err.find("-not_before") ==
          std::string::npos)
    SKIP("openssl req has no -not_before");

  policy = makePolicy(PKI{root, intermediate, signer});
  const x509::Certificate early =
      makeCertificate("earlyint", "longroot", IntermediateExt, "1");
  const x509::Certificate late = makeCertificate(
      "latesigner", "earlyint", SignerExt, "3650",
      {"-not_before", "20400101000000Z", "-not_after",
                                "20450101000000Z"});
  policy.time = late.notBefore + 60;
  policy.allowExpired = true;
  CHECK(!verify(late, {early}, root, policy, error));
  CHECK_CONTAINS(error, "was issued outside the validity of");

  // The same intermediate renewed with its key, in both orders.
  const std::string d = ut::tmpDir() + "/";
  harness::runOpenSSL({"x509", "-req", "-in", d + "earlyint.csr", "-CA",
                       d + "longroot.pem", "-CAkey", d + "longroot.key",
                       "-set_serial", "4711", "-days", "8900", "-extfile",
                       d + "earlyint.ext", "-out", d + "renewed.pem"});
  const x509::Certificate renewed = readCertificate(d + "renewed.pem");
  REQUIRE(renewed.subjectName == early.subjectName);
  CHECK(verify(late, {renewed, early}, root, policy, error));
  CHECK(verify(late, {early, renewed}, root, policy, error));
}

TEST("the extended key usage of issuers and pinned intermediates") {
  harness::requireOpenSSL();
  const PKI pki = makePKI();
  std::string error;

  // A signer with a sub-purpose, issued by an intermediate with the
  // purpose and no marker, as in Apple's older chains.
  const char *const subPurpose = "1.2.840.113635.100.4.1.1";
  const x509::Certificate plain = makeCertificate(
      "plainint", "root",
      "basicConstraints=critical,CA:TRUE\n"
      "keyUsage=critical,digitalSignature,keyCertSign,cRLSign\n"
      "extendedKeyUsage=critical,1.2.840.113635.100.4.1\n");
  const x509::Certificate sub = makeCertificate(
      "subsigner", "plainint",
      "basicConstraints=critical,CA:FALSE\n"
      "keyUsage=critical,digitalSignature\n"
      "extendedKeyUsage=critical,1.2.840.113635.100.4.1.1\n");
  trust::Policy policy;
  policy.time = sub.notBefore + 60;
  policy.extendedKeyUsage = subPurpose;
  CHECK(!verify(sub, {plain}, pki.root, policy, error));
  CHECK_CONTAINS(error, "is not valid for the purpose " +
                            std::string(subPurpose));
  policy.issuerExtendedKeyUsage = PurposeOID;
  CHECK(verify(sub, {plain}, pki.root, policy, error));

  const std::string pin = util::toHex(crypto::hash(crypto::SHA256, plain.der));
  policy.intermediateFingerprints = {pin};
  CHECK(verify(sub, {plain}, pki.root, policy, error));
  policy.intermediateFingerprints = {std::string(64, '0')};
  CHECK(!verify(sub, {plain}, pki.root, policy, error));
  CHECK_CONTAINS(error, "is not a certificate that is accepted as an "
                        "intermediate (SHA-256 " + pin + ")");

  // An issuer for another purpose fails with the issuer's purpose too.
  policy.intermediateFingerprints.clear();
  policy.issuerExtendedKeyUsage = "1.2.3.4";
  CHECK(!verify(sub, {plain}, pki.root, policy, error));
  CHECK_CONTAINS(error, "is not valid for the purpose 1.2.3.4");
}

TEST("certificates that issued each other") {
  harness::requireOpenSSL();
  makeCertificate("root", "", RootExt);
  makeCertificate("a", "root", RootExt);
  makeCertificate("b", "a", RootExt);
  const std::string d = ut::tmpDir() + "/";
  std::vector<x509::Certificate> untrusted;

  // Without the limit, twelve of each allow millions of paths.
  for (int i = 0; i < 24; ++i) {
    const std::string name = i % 2 ? "a" : "b", issuer = i % 2 ? "b" : "a";
    const std::string out = d + "cross" + std::to_string(i) + ".pem";
    harness::runOpenSSL({"x509", "-req", "-in", d + name + ".csr", "-CA",
                         d + issuer + ".pem", "-CAkey", d + issuer + ".key",
                         "-set_serial", std::to_string(100 + i), "-days",
                         "3650", "-extfile", d + "a.ext", "-out", out});
    untrusted.push_back(readCertificate(out));
  }

  const x509::Certificate signer = makeCertificate("signer", "a", SignerExt);
  trust::Policy policy;
  policy.time = signer.notBefore + 60;
  std::string error;
  CHECK(!verify(signer, untrusted, readCertificate(d + "root.pem"), policy,
                error));
  CHECK_EQ(error, "too many possible certificate chains");

  // The link to the anchor is found, whatever its position.
  untrusted.insert(untrusted.begin(), readCertificate(d + "a.pem"));
  CHECK(verify(signer, untrusted, readCertificate(d + "root.pem"), policy,
               error));
}

TEST("policies for anchors that are not trusted") {
  harness::requireOpenSSL();
  const char *const purposeLine = "extendedKeyUsage=1.2.840.113635.100.4.1\n";
  const x509::Certificate root = makeCertificate("aroot", "", RootExt);
  const x509::Certificate signer = makeCertificate(
      "nonrepudiation", "aroot",
      std::string("keyUsage=critical,nonRepudiation\n") + purposeLine);
  const x509::Certificate withoutUsage =
      makeCertificate("withoutusage", "aroot", purposeLine);
  trust::Policy policy;
  policy.time = signer.notBefore + 60;
  policy.extendedKeyUsage = PurposeOID;
  std::string error;

  // The bits of the key usage.
  CHECK(!verify(signer, {}, root, policy, error));
  CHECK_CONTAINS(error, "may not make digital signatures");
  policy.signerKeyUsage =
      x509::KeyUsageDigitalSignature | x509::KeyUsageContentCommitment;
  CHECK(verify(signer, {}, root, policy, error));
  CHECK(verify(withoutUsage, {}, root, policy, error));
  policy.requireKeyUsage = true;
  CHECK(verify(signer, {}, root, policy, error));
  CHECK(!verify(withoutUsage, {}, root, policy, error));
  CHECK_CONTAINS(error, "may not make digital signatures");

  // No validity period, also not that of the anchor.
  policy.time = root.notAfter + 86400;
  policy.allowExpired = true;
  CHECK(!verify(signer, {}, root, policy, error));
  CHECK_CONTAINS(error, "\"Test aroot\" has expired");
  policy.ignoreValidity = true;
  CHECK(verify(signer, {}, root, policy, error));
  policy.time = 0;
  CHECK(verify(signer, {}, root, policy, error));

  // A self-signed certificate, and a CA as the signer.
  const std::string both =
      "keyUsage=critical,digitalSignature,keyCertSign\n" +
      std::string(purposeLine);
  const x509::Certificate self = makeCertificate("self", "", both);
  const x509::Certificate ca = makeCertificate(
      "ca", "aroot", "basicConstraints=critical,CA:TRUE\n" + both);
  CHECK(!verify(self, {}, self, policy, error));
  CHECK(!verify(ca, {}, root, policy, error));
  CHECK_CONTAINS(error, "is a certification authority");
  policy.allowCASigner = true;
  std::vector<x509::Certificate> path;
  CHECK(trust::verifyChain(self, {self}, {self.der}, policy, path, error));
  CHECK_EQ(path.size(), 1u);
  CHECK(verify(ca, {}, root, policy, error));
  CHECK(!verify(self, {self}, root, policy, error));

  // Critical extensions of one family.
  const x509::Certificate marked = makeCertificate(
      "marked", "aroot", both + "1.2.3.4=critical,ASN1:NULL\n");
  CHECK(!verify(marked, {}, root, policy, error));
  policy.knownExtensionArc = "1.2.3";
  CHECK(verify(marked, {}, root, policy, error));
  policy.knownExtensionArc = "1.2.3.4";
  CHECK(!verify(marked, {}, root, policy, error));
  policy.knownExtensionArc = "1.2.33";
  CHECK(!verify(marked, {}, root, policy, error));
  CHECK_CONTAINS(error, "unsupported critical extension 1.2.3.4");
}
