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

#include "common/crypto/x509/x509.h"

#include <functional>

#include "common/crypto/der/der.h"
#include "common/tests/harness/certificates.h"
#include "common/tests/harness/openssl.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

util::Bytes readDER(const std::vector<std::string> &command) {
  const std::string out = ut::tmpDir() + "/out.der";
  std::vector<std::string> args = command;
  args.insert(args.end(), {"-outform", "DER", "-out", out});
  harness::runOpenSSL(args);
  std::string data;
  REQUIRE(ut::readFile(out, data));
  return util::toBytes(data);
}

// The command that writes an RSA key in PKCS#1, the only form of LibreSSL.
std::vector<std::string> traditionalRSA(const std::string &path) {
  std::vector<std::string> command = {"rsa", "-in", path};

  if (harness::isOpenSSL3())
    command.push_back("-traditional");

  return command;
}

// A DER element: the tag and the content as hexadecimal digits.
std::string tlv(const std::string &tag, const std::string &content) {
  const size_t size = content.size() / 2;
  util::Bytes length;

  if (size > 255)
    length = {0x82, static_cast<uint8_t>(size >> 8),
              static_cast<uint8_t>(size & 0xff)};
  else if (size > 127)
    length = {0x81, static_cast<uint8_t>(size)};
  else
    length = {static_cast<uint8_t>(size)};

  return tag + util::toHex(length) + content;
}

// The elements of a certificate, to put one together that openssl does not
// write.
struct CertificateParts {
  std::vector<util::Bytes> tbs; // [0], serial, algorithm, ..., [3]
  util::Bytes algorithm;
  util::Bytes signature; // with the byte of the unused bits
  util::Bytes rest;      // after the signature
};

std::vector<util::Bytes> split(const util::Bytes &encoding) {
  der::Reader outer(encoding);
  der::Element list, element;
  std::vector<util::Bytes> result;
  REQUIRE(outer.next(list));
  der::Reader reader(list);

  while (!reader.atEnd()) {
    REQUIRE(reader.next(element));
    result.push_back(element.getEncoding());
  }

  return result;
}

bool parsesWith(const util::Bytes &certificate,
                const std::function<void(CertificateParts &)> &edit) {
  const std::vector<util::Bytes> top = split(certificate);
  REQUIRE(top.size() == 3);
  der::Reader reader(top[2]);
  der::Element bits;
  REQUIRE(reader.next(bits));
  CertificateParts parts = {split(top[0]), top[1], bits.getContent(), {}};
  REQUIRE(parts.tbs.size() == 8);
  edit(parts);
  const util::Bytes changed = der::sequence(
      {der::sequence(parts.tbs), parts.algorithm,
       der::encode(der::TagBitString, parts.signature), parts.rest});
  x509::Certificate result;
  std::string error;
  return x509::parseCertificate(changed, result, error);
}

x509::Certificate readCertificate(const std::string &pem) {
  x509::Certificate certificate;
  std::string error;
  REQUIRE(x509::parseCertificate(readDER({"x509", "-in", pem}), certificate,
                                 error));
  return certificate;
}

} // unnamed namespace

TEST("a P-384 certificate signed with SHA-384 by openssl") {
  harness::runOpenSSL({"req", "-new", "-x509", "-newkey", "ec", "-pkeyopt",
                       "ec_paramgen_curve:secp384r1", "-pkeyopt",
                       "ec_param_enc:named_curve", "-sha384", "-nodes",
                       "-subj", "/CN=Test", "-keyout", "key.pem", "-out",
                       "cert.pem"});
  x509::Certificate cert = readCertificate("cert.pem");
  REQUIRE(cert.ecKey.curve == crypto::P384);
  std::string error;
  CHECK(x509::isSignedBy(cert, cert, error));
  util::Bytes signature;
  REQUIRE(x509::decodeECDSASignature(cert.signature, crypto::P384, signature));
  const util::Bytes digest = crypto::hash(crypto::SHA384, cert.tbs);

  for (const crypto::Backend *backend : crypto::getBackends()) {
    ut::Context context(backend->getName());
    CHECK(backend->verifyECDSA(cert.ecKey, crypto::SHA384, digest.data(),
                               digest.size(), signature, error));
  }

  cert.signature.push_back(0);
  CHECK(!x509::isSignedBy(cert, cert, error));
}

TEST("the fields of certificates") {
  const harness::TestPKI pki = harness::makeTestPKI();
  const x509::Certificate leaf = readCertificate(pki.leafPEM);
  const x509::Certificate intermediate =
      readCertificate(pki.intermediatePEM);
  const x509::Certificate root = readCertificate(pki.rootPEM);

  CHECK_EQ(leaf.commonName, "Developer ID Application: Test (TEAM123456)");
  CHECK_EQ(leaf.subject.at("OU"), "TEAM123456");
  CHECK_EQ(leaf.subject.at("C"), "US");
  CHECK_EQ(util::toHex(leaf.serial), "03");
  CHECK(leaf.keyType == x509::RSA_KEY);
  CHECK_EQ(leaf.extensions.count("1.2.840.113635.100.6.1.13"), 1u);
  CHECK_EQ(leaf.policies.count("1.2.840.113635.100.5.1"), 1u);
  // codeSigning, from extendedKeyUsage=critical,codeSigning.
  CHECK(leaf.extendedKeyUsages ==
        std::set<std::string>{"1.3.6.1.5.5.7.3.3"});
  CHECK(root.extendedKeyUsages.empty());
  CHECK_EQ(intermediate.extensions.count("1.2.840.113635.100.6.2.6"), 1u);
  CHECK(leaf.notAfter > leaf.notBefore);

  // The modulus that openssl prints.
  const std::string modulus =
      harness::runOpenSSL({"x509", "-in", pki.leafPEM, "-noout",
                           "-modulus"})
          .out;
  std::string hex = util::toHex(leaf.rsaKey.modulus);

  for (char &c : hex)
    c = static_cast<char>(toupper(c));

  CHECK_EQ(modulus, "Modulus=" + hex + "\n");

  const std::string fingerprint =
      harness::runOpenSSL({"x509", "-in", pki.leafPEM, "-noout",
                           "-fingerprint", "-sha1"})
          .out;
  std::string colons;

  for (size_t i = 0; i < 40; i += 2)
    colons += (i ? ":" : "") + x509::getFingerprint(leaf).substr(i, 2);

  CHECK_CONTAINS(fingerprint, colons);

  std::string error;
  CHECK(x509::isSignedBy(leaf, intermediate, error));
  CHECK(x509::isSignedBy(intermediate, root, error));
  CHECK(x509::isSignedBy(root, root, error));
  CHECK(!x509::isSignedBy(leaf, root, error));

  x509::Certificate changed = leaf;
  changed.tbs[changed.tbs.size() / 2] ^= 1;
  CHECK(!x509::isSignedBy(changed, intermediate, error));
}

TEST("certificates with a changed structure are refused") {
  harness::makeTestPKI();
  const util::Bytes good =
      readCertificate(ut::tmpDir() + "/pki/leaf.pem").der;
  const util::Bytes sha384 = der::sequence(
      {der::oid("1.2.840.113549.1.1.12"), der::null()});
  const auto version = [](int64_t number) {
    return der::encode(der::contextTag(0, true), der::integer(number));
  };
  CHECK(parsesWith(good, [](CertificateParts &) {}));

  // The algorithms are different, or have other parameters than NULL.
  CHECK(!parsesWith(good, [&](CertificateParts &parts) {
    parts.algorithm = sha384;
  }));
  CHECK(parsesWith(good, [&](CertificateParts &parts) {
    parts.algorithm = parts.tbs[2] = sha384;
  }));

  for (const util::Bytes &parameters :
       {der::integer(1), der::encode(der::TagNull, util::Bytes(1, 0)),
        der::encode(der::TagSequence, util::Bytes())})
    CHECK(!parsesWith(good, [&](CertificateParts &parts) {
      parts.algorithm = parts.tbs[2] = der::sequence(
          {der::oid("1.2.840.113549.1.1.11"), parameters});
    }));

  CHECK(!parsesWith(good, [&](CertificateParts &parts) {
    parts.algorithm = parts.tbs[2] =
        der::sequence({der::oid("1.2.840.113549.1.1.11"), der::null(),
                       der::null()});
  }));

  // More elements than a certificate has.
  CHECK(!parsesWith(good, [](CertificateParts &parts) {
    parts.rest = der::null();
  }));
  CHECK(!parsesWith(good, [](CertificateParts &parts) {
    parts.tbs.push_back(der::null());
  }));
  CHECK(!parsesWith(good, [](CertificateParts &parts) {
    parts.tbs.insert(parts.tbs.begin() + 7, der::null());
  }));
  CHECK(!parsesWith(good, [](CertificateParts &parts) {
    parts.tbs.push_back(parts.tbs[7]);
  }));

  // The unique identifiers of X.509 v2 come before the extensions.
  CHECK(parsesWith(good, [](CertificateParts &parts) {
    parts.tbs.insert(parts.tbs.begin() + 7,
                     der::encode(der::contextTag(1, false),
                                 util::Bytes(2, 0)));
  }));
  CHECK(!parsesWith(good, [](CertificateParts &parts) {
    parts.tbs.push_back(
        der::encode(der::contextTag(1, false), util::Bytes(2, 0)));
  }));

  CHECK(!parsesWith(good, [](CertificateParts &parts) {
    parts.signature[0] = 1;
  }));

  CHECK(parsesWith(good, [&](CertificateParts &parts) {
    parts.tbs[0] = version(1);
  }));

  for (int64_t number : {int64_t(-1), int64_t(3), int64_t(1) << 40})
    CHECK(!parsesWith(good, [&](CertificateParts &parts) {
      parts.tbs[0] = version(number);
    }));
}

TEST("extensions with a text") {
  harness::requireOpenSSL();
  x509::Certificate certificate;
  std::string error;
  const std::string der = harness::makeCertificate(
      "dated", "",
      "1.2.840.113635.100.6.1.33=ASN1:UTF8String:20200101000000Z\n"
      "1.2.840.113635.100.6.1.13=ASN1:NULL\n");
  REQUIRE(x509::parseCertificate(util::toBytes(der), certificate, error));
  CHECK_EQ(certificate.extensions.count("1.2.840.113635.100.6.1.13"), 1u);
  CHECK_EQ(certificate.extensionTexts.count("1.2.840.113635.100.6.1.13"), 0u);
  CHECK_EQ(certificate.extensionTexts["1.2.840.113635.100.6.1.33"],
           "20200101000000Z");
}

TEST("an EC leaf key") {
  const harness::TestPKI pki = harness::makeTestPKI("ec:P-256");
  const x509::Certificate leaf = readCertificate(pki.leafPEM);
  CHECK(leaf.keyType == x509::EC_KEY);
  CHECK_EQ(leaf.ecKey.x.size(), 32u);

  x509::PrivateKey key;
  std::string error;
  REQUIRE(x509::parsePrivateKey(readDER({"pkey", "-in", pki.leafKey}), key,
                                error));
  CHECK(key.type == x509::EC_KEY);
  CHECK(x509::matches(key, leaf));

  // SEC 1 (openssl ec) instead of PKCS#8.
  REQUIRE(x509::parsePrivateKey(readDER({"ec", "-in", pki.leafKey}), key,
                                error));
  CHECK(x509::matches(key, leaf));
}

TEST("an EC key with explicit parameters of P-256") {
  const harness::TestPKI pki = harness::makeTestPKI("ec:P-256");
  const x509::Certificate leaf = readCertificate(pki.leafPEM);
  const std::string sec1 = ut::tmpDir() + "/explicit-sec1.pem";
  const std::string pkcs8 = ut::tmpDir() + "/explicit-pkcs8.pem";
  const std::string p12 = ut::tmpDir() + "/explicit.p12";

  // The form of the generator follows that of the public key.
  for (const char *form : {"uncompressed", "compressed"}) {
    ut::Context context(form);
    harness::runOpenSSL({"ec", "-in", pki.leafKey, "-param_enc", "explicit",
                         "-conv_form", form, "-out", sec1});
    harness::runOpenSSL({"pkcs8", "-topk8", "-nocrypt", "-in", sec1, "-out",
                         pkcs8});
    harness::runOpenSSL({"pkcs12", "-export", "-inkey", sec1, "-in",
                         pki.leafPEM, "-out", p12, "-passout",
                         "pass:secret"});

    for (const std::string &path : {sec1, pkcs8, p12}) {
      ut::Context file(path);
      std::string data, error;
      REQUIRE(ut::readFile(path, data));
      // The OID of a prime field is in the explicit parameters only.
      std::vector<std::pair<std::string, util::Bytes>> blocks;

      if (path != p12) {
        REQUIRE(x509::parsePEM(data, blocks, error));
        REQUIRE(!blocks.empty());
        CHECK_CONTAINS(util::toHex(blocks.back().second), "06072a8648ce3d0101");
      }

      x509::KeyFile contents;
      REQUIRE(x509::readKeyFile(util::toBytes(data), "secret", contents,
                                error) == x509::PKCS12_OK);
      REQUIRE(contents.keys.size() == 1);
      CHECK(x509::matches(contents.keys[0], leaf));
    }
  }
}

TEST("private keys on P-384") {
  const harness::TestPKI pki = harness::makeTestPKI("ec:P-384");
  const x509::Certificate leaf = readCertificate(pki.leafPEM);
  const std::string sec1 = ut::tmpDir() + "/sec1.pem";
  const std::string der = ut::tmpDir() + "/sec1.der";
  harness::runOpenSSL({"ec", "-in", pki.leafKey, "-out", sec1});
  harness::runOpenSSL({"ec", "-in", pki.leafKey, "-outform", "DER", "-out",
                       der});

  for (const std::string &path : {pki.leafKey, sec1}) {
    ut::Context context(path);
    std::string data, error;
    REQUIRE(ut::readFile(path, data));
    x509::KeyFile contents;
    REQUIRE(x509::readKeyFile(util::toBytes(data), "", contents, error) ==
            x509::PKCS12_OK);
    REQUIRE(contents.keys.size() == 1);
    CHECK(contents.keys[0].ec.curve == crypto::P384);
    CHECK(x509::matches(contents.keys[0], leaf));
  }

  std::string data, error;
  x509::PrivateKey key;
  REQUIRE(ut::readFile(der, data));
  REQUIRE(x509::parsePrivateKey(util::toBytes(data), key, error));
  CHECK(x509::matches(key, leaf));

  // Explicit parameters are only known for P-256.
  harness::runOpenSSL({"ec", "-in", pki.leafKey, "-param_enc", "explicit",
                       "-outform", "DER", "-out", der});
  REQUIRE(ut::readFile(der, data));
  CHECK(!x509::parsePrivateKey(util::toBytes(data), key, error));
  CHECK_CONTAINS(error, "P-256 and P-384 keys are supported");
}

TEST("explicit parameters that are not those of P-256") {
  const std::string prime = "ffffffff00000001000000000000000000000000"
                            "ffffffffffffffffffffffff";
  const std::string a = prime.substr(0, 63) + "c";
  const std::string b = "5ac635d8aa3a93e7b3ebbd55769886bc651d06b0cc53b0f63b"
                        "ce3c3e27d2604b";
  const std::string x = "6b17d1f2e12c4247f8bce6e563a440f277037d812deb33a0f4"
                        "a13945d898c296";
  const std::string y = "4fe342e2fe1a7f9b8ee7eb4a7c0f9e162bce33576b315ececb"
                        "b6406837bf51f5";
  // The generator with the other y: also a point of the curve.
  const std::string otherY = "b01cbd1c01e58065711814b583f061e9d431cca994cea1"
                             "313449bf97c840ae0a";
  const std::string order = "ffffffff00000000ffffffffffffffffbce6faada7179e"
                            "84f3b9cac2fc632551";
  const std::string seed = "c49d360886e704936a6678e1139d26b7819f7e90";
  const std::string primeField = "06072a8648ce3d0101";
  const std::string number = "0201";

  const auto change = [](std::string hex) {
    hex.back() = hex.back() == '1' ? '3' : '1';
    return hex;
  };
  const auto field = [&](const std::string &oid, const std::string &p) {
    return tlv("30", oid + tlv("02", "00" + p));
  };
  const auto curve = [&](const std::string &first, const std::string &second,
                         const std::string &rest) {
    return tlv("30", tlv("04", first) + tlv("04", second) + rest);
  };
  const std::string v1 = number + "01", good = field(primeField, prime);
  const std::string seedBits = tlv("03", "00" + seed);
  const std::string plain = curve(a, b, "");
  const std::string g = tlv("04", "04" + x + y), n = tlv("02", "00" + order);
  const std::string h = number + "01";

  const struct {
    const char *name;
    std::string parameters;
    bool ok;
  } cases[] = {
      {"all", v1 + good + curve(a, b, seedBits) + g + n + h, true},
      {"no seed", v1 + good + plain + g + n + h, true},
      {"no cofactor", v1 + good + plain + g + n, true},
      {"compressed", v1 + good + plain + tlv("04", "03" + x) + n + h, true},
      {"version 0", number + "00" + good + plain + g + n + h, false},
      {"version 2", number + "02" + good + plain + g + n + h, false},
      {"no version", good + plain + g + n + h, false},
      {"binary field",
       v1 + field("06072a8648ce3d0102", prime) + plain + g + n + h, false},
      {"prime", v1 + field(primeField, change(prime)) + plain + g + n + h,
       false},
      {"more after the prime",
       v1 + tlv("30", primeField + tlv("02", "00" + prime) + h) + plain + g +
           n + h,
       false},
      {"a", v1 + good + curve(change(a), b, "") + g + n + h, false},
      {"a with a zero", v1 + good + curve("00" + a, b, "") + g + n + h, false},
      {"b", v1 + good + curve(a, change(b), "") + g + n + h, false},
      {"seed",
       v1 + good + curve(a, b, tlv("03", "00" + change(seed))) + g + n + h,
       false},
      {"more after the seed", v1 + good + curve(a, b, seedBits + h) + g + n + h,
       false},
      {"generator x", v1 + good + plain + tlv("04", "04" + change(x) + y) + n +
                          h,
       false},
      {"generator y", v1 + good + plain + tlv("04", "04" + x + otherY) + n + h,
       false},
      {"compressed, other y", v1 + good + plain + tlv("04", "02" + x) + n + h,
       false},
      {"hybrid generator", v1 + good + plain + tlv("04", "07" + x + y) + n + h,
       false},
      {"no generator", v1 + good + plain + n + h, false},
      {"order", v1 + good + plain + g + tlv("02", "00" + change(order)) + h,
       false},
      {"no order", v1 + good + plain + g, false},
      {"cofactor", v1 + good + plain + g + n + number + "02", false},
      {"more after the cofactor", v1 + good + plain + g + n + h + h, false},
      {"empty", "", false}};

  const std::string scalar = tlv("04", std::string(62, '0') + "07");
  const std::string named = "06082a8648ce3d030107";
  const std::string p384 = "06052b81040022";
  const std::string ecKey = "06072a8648ce3d0201";
  const auto makeSEC1 = [&](const std::string &parameters) {
    return tlv("30", h + scalar +
                         (parameters.empty() ? "" : tlv("a0", parameters)));
  };
  const auto makePKCS8 = [&](const std::string &outer,
                             const std::string &inner) {
    return tlv("30", number + "00" + tlv("30", ecKey + outer) +
                         tlv("04", makeSEC1(inner)));
  };
  const auto isAccepted = [](const std::string &hex) {
    util::Bytes der;
    REQUIRE(util::fromHex(hex, der));
    x509::PrivateKey key;
    std::string error;
    const bool ok = x509::parsePrivateKey(der, key, error);
    CHECK_EQ(ok, error.empty());
    return ok && key.type == x509::EC_KEY && key.ec.curve == crypto::P256;
  };

  for (const auto &entry : cases) {
    ut::Context context(entry.name);
    const std::string parameters = tlv("30", entry.parameters);
    CHECK_EQ(isAccepted(makeSEC1(parameters)), entry.ok);
    CHECK_EQ(isAccepted(makePKCS8(parameters, "")), entry.ok);
    CHECK_EQ(isAccepted(makePKCS8(named, parameters)), entry.ok);
    CHECK_EQ(isAccepted(makePKCS8(parameters, named)), entry.ok);
  }

  // The parameters inside and outside must both be those of P-256.
  CHECK(isAccepted(makePKCS8(named, named)));
  CHECK(!isAccepted(makePKCS8(p384, named)));
  CHECK(!isAccepted(makePKCS8(named, p384)));
  CHECK(!isAccepted(makePKCS8("", named)));
  CHECK(!isAccepted(makePKCS8("0500", "")));
  CHECK(!isAccepted(makeSEC1("")));
  CHECK(!isAccepted(makeSEC1(named + named)));
}

// macOS 26 refuses such a certificate (CSSMERR_TP_INVALID_CERTIFICATE).
TEST("explicit parameters in a certificate are not accepted") {
  const harness::TestPKI pki = harness::makeTestPKI("ec:P-256");
  const std::string d = ut::tmpDir() + "/";
  harness::runOpenSSL({"ec", "-in", pki.leafKey, "-param_enc", "explicit",
                       "-out", d + "explicit.key"});
  harness::runOpenSSL({"req", "-new", "-x509", "-key", d + "explicit.key",
                       "-subj", "/CN=Explicit", "-out", d + "explicit.crt"});
  const x509::Certificate certificate = readCertificate(d + "explicit.crt");
  CHECK_CONTAINS(util::toHex(certificate.tbs), "06072a8648ce3d0101");
  CHECK(certificate.keyType == x509::UNKNOWN_KEY_TYPE);
}

TEST("private keys in PKCS#8 and PKCS#1") {
  const harness::TestPKI pki = harness::makeTestPKI();
  const x509::Certificate leaf = readCertificate(pki.leafPEM);
  const x509::Certificate root = readCertificate(pki.rootPEM);
  x509::PrivateKey key;
  std::string error;
  REQUIRE(x509::parsePrivateKey(readDER({"pkey", "-in", pki.leafKey}), key,
                                error));
  CHECK(key.type == x509::RSA_KEY);
  CHECK(x509::matches(key, leaf));
  CHECK(!x509::matches(key, root));

  REQUIRE(x509::parsePrivateKey(
      readDER(traditionalRSA(pki.leafKey)), key, error));
  CHECK(x509::matches(key, leaf));

  CHECK(!x509::parsePrivateKey(util::toBytes("junk"), key, error));
}

TEST("identities of PEM and PKCS#12 files") {
  const harness::TestPKI pki = harness::makeTestPKI();

  for (const std::string &path : {pki.identityPEM, pki.identityP12}) {
    ut::Context context(path);
    std::string data;
    REQUIRE(ut::readFile(path, data));
    x509::KeyFile contents;
    std::string error;
    REQUIRE(x509::readKeyFile(util::toBytes(data), "secret", contents,
                              error) == x509::PKCS12_OK);
    const std::vector<x509::Identity> identities =
        x509::buildIdentities(contents);
    REQUIRE(identities.size() == 1);
    REQUIRE(identities[0].chain.size() == 3);
    CHECK_EQ(identities[0].chain[0].commonName,
             "Developer ID Application: Test (TEAM123456)");
    CHECK_EQ(identities[0].chain[1].commonName, "Test Developer ID CA");
    CHECK_EQ(identities[0].chain[2].commonName, "Test Root CA");
  }
}

TEST("PEM files") {
  std::vector<std::pair<std::string, util::Bytes>> blocks;
  std::string error;
  REQUIRE(x509::parsePEM("junk\n-----BEGIN A B-----\nAAEC\n-----END A B-----"
                         "\n-----BEGIN C-----\n/w==\n-----END C-----\n",
                         blocks, error));
  REQUIRE(blocks.size() == 2);
  CHECK_EQ(blocks[0].first, "A B");
  CHECK_EQ(util::toHex(blocks[0].second), "000102");
  CHECK_EQ(util::toHex(blocks[1].second), "ff");

  CHECK(!x509::parsePEM("-----BEGIN X-----\nAA==\n", blocks, error));
  // Encrypted blocks are returned as they are.
  REQUIRE(x509::parsePEM("-----BEGIN ENCRYPTED PRIVATE KEY-----\nAA==\n"
                         "-----END ENCRYPTED PRIVATE KEY-----\n"
                         "-----BEGIN RSA PRIVATE KEY-----\r\n"
                         "Proc-Type: 4,ENCRYPTED\r\n"
                         "DEK-Info: AES-128-CBC,00\r\n\r\n/w==\r\n"
                         "-----END RSA PRIVATE KEY-----\n",
                         blocks, error));
  REQUIRE(blocks.size() == 2);
  CHECK_EQ(util::toHex(blocks[0].second), "00");
  CHECK_EQ(util::toHex(blocks[1].second), "ff");

  CHECK(!x509::parsePEM("-----BEGIN X-----\nProc-Type: 4,MIC-ONLY\n\nAA==\n"
                        "-----END X-----\n",
                        blocks, error));
  CHECK_CONTAINS(error, "unsupported headers");
}

TEST("encrypted PEM keys as OpenSSL writes them") {
  harness::requireOpenSSL3();

  for (const char *type : {"rsa:2048", "ec:P-256", "ec:P-384"}) {
    const harness::TestPKI pki = harness::makeTestPKI(type, type);
    const x509::Certificate leaf = readCertificate(pki.leafPEM);
    const std::string out = ut::tmpDir() + "/encrypted.pem";
    const std::vector<std::vector<std::string>> commands = {
        {"pkcs8", "-topk8", "-v2", "aes-128-cbc"},
        {"pkcs8", "-topk8", "-v2", "aes-192-cbc"},
        {"pkcs8", "-topk8", "-v2", "aes-256-cbc", "-v2prf", "hmacWithSHA1"},
        {"pkcs8", "-topk8", "-v2", "des3", "-v2prf", "hmacWithSHA512"},
        {"pkey", "-traditional", "-aes-128-cbc"},
        {"pkey", "-traditional", "-aes-192-cbc"},
        {"pkey", "-traditional", "-aes-256-cbc"},
        {"pkey", "-traditional", "-des-ede3-cbc"}};

    for (const std::vector<std::string> &command : commands) {
      std::string name = type;

      for (const std::string &word : command)
        name += " " + word;

      ut::Context context(name);
      std::vector<std::string> args = command;
      args.insert(args.end(), {"-in", pki.leafKey, "-out", out, "-passout",
                               "pass:secret"});
      harness::runOpenSSL(args);
      std::string data, error;
      REQUIRE(ut::readFile(out, data));
      CHECK_CONTAINS(data, "ENCRYPTED");
      x509::KeyFile contents;
      REQUIRE(x509::readKeyFile(util::toBytes(data), "secret", contents,
                                error) == x509::PKCS12_OK);
      REQUIRE(contents.keys.size() == 1);
      CHECK(x509::matches(contents.keys[0], leaf));

      for (const char *password : {"", "Secret"}) {
        x509::KeyFile nothing;
        CHECK(x509::readKeyFile(util::toBytes(data), password, nothing,
                                error) == x509::PKCS12_WRONG_PASSWORD);
        CHECK(nothing.keys.empty());
        CHECK_CONTAINS(error, "cannot decrypt the private key");
      }
    }

    // Other algorithms lock the file, too; the password then tells them.
    const std::vector<std::vector<std::string>> others = {
        {"pkcs8", "-topk8", "-v2", "camellia-128-cbc"},
        {"pkcs8", "-topk8", "-scrypt"},
        {"pkey", "-traditional", "-camellia-128-cbc"}};

    for (const std::vector<std::string> &command : others) {
      ut::Context context(command.back());
      std::vector<std::string> args = command;
      args.insert(args.end(), {"-in", pki.leafKey, "-out", out, "-passout",
                               "pass:secret"});
      harness::runOpenSSL(args);
      std::string data, error;
      REQUIRE(ut::readFile(out, data));
      x509::KeyFile contents;
      CHECK(x509::readKeyFile(util::toBytes(data), "", contents, error) ==
            x509::PKCS12_WRONG_PASSWORD);
      CHECK(x509::readKeyFile(util::toBytes(data), "secret", contents,
                              error) == x509::PKCS12_INVALID);
      CHECK_CONTAINS(error, "is not supported");
    }
  }
}
