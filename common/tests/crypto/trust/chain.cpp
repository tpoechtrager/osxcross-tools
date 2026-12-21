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

x509::Certificate readCertificate(const std::string &pem) {
  const std::string out = ut::tmpDir() + "/out.der";
  harness::runOpenSSL({"x509", "-in", pem, "-outform", "DER", "-out", out});
  std::string data;
  REQUIRE(ut::readFile(out, data));
  x509::Certificate certificate;
  std::string error;
  REQUIRE(x509::parseCertificate(util::toBytes(data), certificate, error));
  return certificate;
}

// Makes <tmp>/<name>.key and a certificate with the extensions 'ext'
// (an openssl extension file), signed by <tmp>/<issuer>.key and
// <issuer>.pem, or self-signed if 'issuer' is empty.
x509::Certificate makeCertificate(const std::string &name,
                                  const std::string &issuer,
                                  const std::string &ext,
                                  const std::string &days = "3650") {
  const std::string d = ut::tmpDir() + "/";
  harness::generateKey("rsa:2048", name + ".key");
  REQUIRE(ut::writeFile(d + name + ".ext", ext));
  harness::runOpenSSL({"req", "-new", "-key", d + name + ".key", "-out",
                       d + name + ".csr", "-subj",
                       "/CN=Test " + name + "/O=Test"});

  if (issuer.empty())
    harness::runOpenSSL({"x509", "-req", "-in", d + name + ".csr",
                         "-signkey", d + name + ".key", "-days", days,
                         "-extfile", d + name + ".ext", "-out",
                         d + name + ".pem"});
  else
    harness::runOpenSSL({"x509", "-req", "-in", d + name + ".csr", "-CA",
                         d + issuer + ".pem", "-CAkey", d + issuer + ".key",
                         "-set_serial", "7", "-days", days, "-extfile",
                         d + name + ".ext", "-out", d + name + ".pem"});

  return readCertificate(d + name + ".pem");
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
