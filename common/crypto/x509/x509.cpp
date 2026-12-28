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

#include <cctype>

#include "common/base/util/text.h"
#include "common/crypto/der/der.h"

namespace x509 {

namespace {

const char *const OIDRSA = "1.2.840.113549.1.1.1";
const char *const OIDECPublicKey = "1.2.840.10045.2.1";
const char *const OIDP256 = "1.2.840.10045.3.1.7";
const char *const OIDP384 = "1.3.132.0.34";
const char *const OIDPrimeField = "1.2.840.10045.1.1";
const char *const OIDCertificatePolicies = "2.5.29.32";
const char *const OIDExtendedKeyUsage = "2.5.29.37";
const char *const OIDBasicConstraints = "2.5.29.19";
const char *const OIDKeyUsage = "2.5.29.15";
const char *const OIDSubjectKeyIdentifier = "2.5.29.14";
const char *const OIDAuthorityKeyIdentifier = "2.5.29.35";

// Signatures that findIssuer() checks among certificates of one name.
const size_t MaxIssuerChecks = 16;

bool fail(const std::string &message, std::string &error) {
  error = message;
  return false;
}

std::string getAttributeName(const std::string &oid) {
  static const char *const Names[][2] = {
      {"2.5.4.3", "CN"},  {"2.5.4.11", "OU"}, {"2.5.4.10", "O"},
      {"2.5.4.6", "C"},   {"2.5.4.8", "ST"},  {"2.5.4.7", "L"},
      {"1.2.840.113549.1.9.1", "emailAddress"},
      {"0.9.2342.19200300.100.1.1", "UID"}};

  for (const auto &name : Names) {
    if (oid == name[0])
      return name[1];
  }

  return oid;
}

bool parseName(const der::Element &name,
               std::map<std::string, std::string> &attributes) {
  der::Reader rdns(name);

  while (!rdns.atEnd()) {
    der::Element set, attribute, type, value;

    if (!rdns.read(der::TagSet, set))
      return false;

    der::Reader setReader(set);

    while (!setReader.atEnd()) {
      std::string oid, text;

      if (!setReader.read(der::TagSequence, attribute))
        return false;

      der::Reader attributeReader(attribute);

      if (!attributeReader.read(der::TagOID, type) ||
          !der::parseOID(type, oid) || !attributeReader.next(value))
        return false;

      if (der::parseString(value, text))
        attributes[getAttributeName(oid)] = text;
    }
  }

  return true;
}

// The OID of an AlgorithmIdentifier and its parameters, if any.
bool parseAlgorithm(const der::Element &element, std::string &oid,
                    der::Element *parameters = nullptr) {
  der::Reader reader(element);
  der::Element type, rest;

  if (!reader.read(der::TagOID, type) || !der::parseOID(type, oid))
    return false;

  if (parameters && reader.next(rest))
    *parameters = rest;

  return true;
}

bool parsePublicKey(const der::Element &spki, Certificate &certificate) {
  der::Reader reader(spki);
  der::Element algorithm, bits, parameters;
  std::string oid, curve;

  if (!reader.read(der::TagSequence, algorithm) ||
      !parseAlgorithm(algorithm, oid, &parameters) ||
      !reader.read(der::TagBitString, bits) || bits.size < 1 ||
      bits.content[0] != 0)
    return false;

  const util::Bytes key(bits.content + 1, bits.content + bits.size);

  if (oid == OIDRSA) {
    der::Reader keyReader(key);
    der::Element sequence, n, e;

    if (!keyReader.read(der::TagSequence, sequence))
      return false;

    der::Reader numbers(sequence);

    if (!numbers.read(der::TagInteger, n) ||
        !numbers.read(der::TagInteger, e) ||
        !der::parseUnsigned(n, certificate.rsaKey.modulus) ||
        !der::parseUnsigned(e, certificate.rsaKey.publicExponent))
      return false;

    certificate.keyType = RSA_KEY;
    return true;
  }

  if (oid == OIDECPublicKey) {
    if (!der::parseOID(parameters, curve))
      return true;

    const crypto::Curve id = curve == OIDP256 ? crypto::P256 :
                             curve == OIDP384 ? crypto::P384 :
                                                crypto::UNKNOWN_CURVE;
    const size_t size = crypto::getCurveFieldSize(id);

    if (!size || key.size() != 1 + 2 * size || key[0] != 4)
      return true;

    certificate.keyType = EC_KEY;
    certificate.ecKey.curve = id;
    certificate.ecKey.x.assign(key.begin() + 1, key.begin() + 1 + size);
    certificate.ecKey.y.assign(key.begin() + 1 + size, key.end());
  }

  return true;
}

bool parseExtensions(const der::Element &wrapper, Certificate &certificate) {
  der::Reader outer(wrapper);
  der::Element list;

  if (!outer.read(der::TagSequence, list) || !outer.atEnd())
    return false;

  der::Reader extensions(list);

  while (!extensions.atEnd()) {
    der::Element extension, type, value, critical;
    std::string oid;
    bool present = false;

    if (!extensions.read(der::TagSequence, extension))
      return false;

    der::Reader fields(extension);

    if (!fields.read(der::TagOID, type) || !der::parseOID(type, oid) ||
        !fields.readOptional(der::TagBoolean, critical, present) ||
        !fields.read(der::TagOctetString, value))
      return false;

    // RFC 5280, 4.2 forbids this; the parser accepts it for codesign -d
    // and trust::verifyChain() rejects it.
    if (!certificate.extensions.insert(oid).second)
      certificate.hasDuplicateExtension = true;

    if (present) {
      if (critical.size != 1 ||
          (critical.content[0] != 0 && critical.content[0] != 0xff))
        return false;

      if (critical.content[0] == 0xff)
        certificate.criticalExtensions.insert(oid);
    }

    der::Reader valueReader(value.content, value.size);
    der::Element text;

    if (valueReader.next(text) && text.tag == der::TagUTF8String)
      certificate.extensionTexts[oid] = util::toString(text.getContent());

    if (oid == OIDBasicConstraints) {
      der::Reader constraintList(value.content, value.size);
      der::Element constraints, element;
      bool hasElement = false;

      if (!constraintList.read(der::TagSequence, constraints) ||
          !constraintList.atEnd())
        return false;

      der::Reader constraintReader(constraints);

      if (!constraintReader.readOptional(der::TagBoolean, element,
                                         hasElement))
        return false;

      if (hasElement)
        certificate.isCA = element.size == 1 && element.content[0] == 0xff;

      if (!constraintReader.readOptional(der::TagInteger, element,
                                         hasElement))
        return false;

      if (hasElement) {
        int64_t length = 0;

        if (!der::parseInteger(element, length) || length < 0 ||
            length > 255)
          return false;

        certificate.pathLength = static_cast<int>(length);
      }

      if (!constraintReader.atEnd())
        return false;

      certificate.hasBasicConstraints = true;
    } else if (oid == OIDSubjectKeyIdentifier) {
      der::Reader identifierReader(value.content, value.size);
      der::Element identifier;

      if (!identifierReader.read(der::TagOctetString, identifier) ||
          !identifierReader.atEnd())
        return false;

      certificate.subjectKeyIdentifier = identifier.getContent();
    } else if (oid == OIDAuthorityKeyIdentifier) {
      // Only a hint for the choice of an issuer: a certificate is not
      // refused for its encoding.
      der::Reader identifierList(value.content, value.size);
      der::Element identifiers, identifier;

      if (identifierList.read(der::TagSequence, identifiers)) {
        der::Reader identifierReader(identifiers);

        if (identifierReader.read(der::contextTag(0, false), identifier))
          certificate.authorityKeyIdentifier = identifier.getContent();
      }
    } else if (oid == OIDKeyUsage) {
      der::Reader usageList(value.content, value.size);
      der::Element bits;

      if (!usageList.read(der::TagBitString, bits) || !usageList.atEnd() ||
          bits.size < 1 || bits.content[0] > 7)
        return false;

      for (size_t i = 1; i < bits.size && i <= 2; ++i) {
        for (int bit = 0; bit < 8; ++bit) {
          if (bits.content[i] & (0x80 >> bit))
            certificate.keyUsage |=
                static_cast<uint16_t>(1 << ((i - 1) * 8 + bit));
        }
      }

      certificate.hasKeyUsage = true;
    } else if (oid == OIDCertificatePolicies) {
      der::Reader policyList(value.content, value.size);
      der::Element policies;

      if (!policyList.read(der::TagSequence, policies))
        return false;

      der::Reader policyReader(policies);

      while (!policyReader.atEnd()) {
        der::Element policy, policyOID;
        std::string text;

        if (!policyReader.read(der::TagSequence, policy))
          return false;

        der::Reader policyFields(policy);

        if (!policyFields.read(der::TagOID, policyOID) ||
            !der::parseOID(policyOID, text))
          return false;

        certificate.policies.insert(text);
      }
    } else if (oid == OIDExtendedKeyUsage) {
      der::Reader usageList(value.content, value.size);
      der::Element usages;

      if (!usageList.read(der::TagSequence, usages))
        return false;

      der::Reader usageReader(usages);

      while (!usageReader.atEnd()) {
        der::Element usage;
        std::string text;

        if (!usageReader.read(der::TagOID, usage) ||
            !der::parseOID(usage, text))
          return false;

        certificate.extendedKeyUsages.insert(text);
      }
    }
  }

  return true;
}

crypto::HashAlgorithm getSignatureHash(const std::string &oid, bool &rsa) {
  struct Algorithm {
    const char *oid;
    crypto::HashAlgorithm hash;
    bool rsa;
  };

  static const Algorithm Algorithms[] = {
      {"1.2.840.113549.1.1.5", crypto::SHA1, true},
      {"1.2.840.113549.1.1.11", crypto::SHA256, true},
      {"1.2.840.113549.1.1.12", crypto::SHA384, true},
      {"1.2.840.113549.1.1.13", crypto::SHA512, true},
      {"1.2.840.10045.4.1", crypto::SHA1, false},
      {"1.2.840.10045.4.3.2", crypto::SHA256, false},
      {"1.2.840.10045.4.3.3", crypto::SHA384, false},
      {"1.2.840.10045.4.3.4", crypto::SHA512, false},
  };

  for (const Algorithm &algorithm : Algorithms) {
    if (oid == algorithm.oid) {
      rsa = algorithm.rsa;
      return algorithm.hash;
    }
  }

  return crypto::UNKNOWN_HASH_ALGORITHM;
}

bool parsePKCS1(const der::Element &sequence, PrivateKey &key) {
  der::Reader reader(sequence);
  der::Element version;
  util::Bytes *const fields[] = {
      &key.rsa.modulus,  &key.rsa.publicExponent, &key.rsa.privateExponent,
      &key.rsa.prime1,   &key.rsa.prime2,         &key.rsa.exponent1,
      &key.rsa.exponent2, &key.rsa.coefficient};

  if (!reader.read(der::TagInteger, version))
    return false;

  for (util::Bytes *field : fields) {
    der::Element element;

    if (!reader.read(der::TagInteger, element) ||
        !der::parseUnsigned(element, *field))
      return false;
  }

  key.type = RSA_KEY;
  return true;
}

// Whether explicit curve parameters (ECParameters, SEC 1, C.2) are those of
// P-256 (SP 800-186, 3.2.1.3), each of them. The seed and the cofactor are
// optional.
bool isExplicitP256(const der::Element &sequence) {
  static const char *const Prime = "ffffffff00000001000000000000000000000000"
                                   "ffffffffffffffffffffffff";
  static const char *const A = "ffffffff00000001000000000000000000000000"
                               "fffffffffffffffffffffffc";
  static const char *const B = "5ac635d8aa3a93e7b3ebbd55769886bc651d06b0"
                               "cc53b0f63bce3c3e27d2604b";
  static const char *const Seed = "c49d360886e704936a6678e1139d26b7819f7e90";
  static const std::string X = "6b17d1f2e12c4247f8bce6e563a440f277037d81"
                               "2deb33a0f4a13945d898c296";
  static const char *const Y = "4fe342e2fe1a7f9b8ee7eb4a7c0f9e162bce3357"
                               "6b315ececbb6406837bf51f5";
  static const char *const Order = "ffffffff00000000ffffffffffffffffbce6faad"
                                   "a7179e84f3b9cac2fc632551";
  der::Reader reader(sequence);
  der::Element version, field, curve, base, order, cofactor;
  der::Element fieldType, prime, a, b, seed;
  bool hasCofactor = false, hasSeed = false;
  int64_t number = 0;
  std::string oid;
  util::Bytes value;

  if (!reader.read(der::TagInteger, version) ||
      !der::parseInteger(version, number) || number != 1 ||
      !reader.read(der::TagSequence, field) ||
      !reader.read(der::TagSequence, curve) ||
      !reader.read(der::TagOctetString, base) ||
      !reader.read(der::TagInteger, order) ||
      !reader.readOptional(der::TagInteger, cofactor, hasCofactor) ||
      !reader.atEnd())
    return false;

  der::Reader fieldReader(field);

  if (!fieldReader.read(der::TagOID, fieldType) ||
      !der::parseOID(fieldType, oid) || oid != OIDPrimeField ||
      !fieldReader.read(der::TagInteger, prime) || !fieldReader.atEnd() ||
      !der::parseUnsigned(prime, value) || util::toHex(value) != Prime)
    return false;

  der::Reader curveReader(curve);

  if (!curveReader.read(der::TagOctetString, a) ||
      util::toHex(a.getContent()) != A ||
      !curveReader.read(der::TagOctetString, b) ||
      util::toHex(b.getContent()) != B ||
      !curveReader.readOptional(der::TagBitString, seed, hasSeed) ||
      !curveReader.atEnd() ||
      (hasSeed &&
       util::toHex(seed.getContent()) != std::string("00") + Seed))
    return false;

  // Uncompressed, or compressed with an odd y.
  const std::string point = util::toHex(base.getContent());

  return (point == "04" + X + Y || point == "03" + X) &&
         der::parseUnsigned(order, value) && util::toHex(value) == Order &&
         (!hasCofactor ||
          (der::parseInteger(cofactor, number) && number == 1));
}

// The curve that the parameters of a private key name, or P-256 if they
// describe it. Apple's tools take no explicit parameters, but the openssl tool
// of macOS writes them. They stay refused in certificates, as macOS does not
// accept those.
crypto::Curve getKeyCurve(const der::Element &parameters) {
  std::string oid;

  if (parameters.tag == der::TagSequence)
    return isExplicitP256(parameters) ? crypto::P256 : crypto::UNKNOWN_CURVE;

  if (!der::parseOID(parameters, oid))
    return crypto::UNKNOWN_CURVE;

  return oid == OIDP256   ? crypto::P256
         : oid == OIDP384 ? crypto::P384
                          : crypto::UNKNOWN_CURVE;
}

// 'outer' has the parameters of PKCS#8, or is null for a key alone. They may
// be there twice, and one of them must be there.
bool parseSEC1(const der::Element &sequence, const der::Element *outer,
               PrivateKey &key) {
  der::Reader reader(sequence);
  der::Element version, scalar, parameters;
  bool present = false;
  crypto::Curve curve = crypto::UNKNOWN_CURVE;

  if (!reader.read(der::TagInteger, version) ||
      !reader.read(der::TagOctetString, scalar) ||
      !reader.readOptional(der::contextTag(0, true), parameters, present))
    return false;

  if (present) {
    der::Reader parameterReader(parameters);
    der::Element element;

    if (!parameterReader.next(element) || !parameterReader.atEnd())
      return false;

    curve = getKeyCurve(element);

    if (curve == crypto::UNKNOWN_CURVE)
      return false;
  }

  if (outer != nullptr) {
    const crypto::Curve outerCurve = getKeyCurve(*outer);

    if (outerCurve == crypto::UNKNOWN_CURVE ||
        (present && outerCurve != curve))
      return false;

    curve = outerCurve;
  } else if (!present) {
    return false;
  }

  key.type = EC_KEY;
  key.ec.curve = curve;
  key.ec.scalar = scalar.getContent();
  return true;
}

// Whether 'data' is a well-formed private key that no identity can use: a
// PKCS#8 key of another algorithm than RSA and ECDSA, or an EC key of a
// curve without support. A key that is damaged is not one of these.
bool isUnsupportedKeyType(const util::Bytes &data) {
  der::Reader top(data);
  der::Element sequence, version, second;

  if (!top.read(der::TagSequence, sequence) || !top.atEnd())
    return false;

  der::Reader fields(sequence);

  if (!fields.read(der::TagInteger, version) || !fields.next(second))
    return false;

  der::Element parameters;
  bool hasParameters = false;

  if (second.tag == der::TagSequence) {
    der::Element privateKey;
    std::string oid;

    if (!parseAlgorithm(second, oid, &parameters) ||
        !fields.read(der::TagOctetString, privateKey))
      return false;

    if (oid != OIDECPublicKey)
      return oid != OIDRSA;

    hasParameters = true;
  } else if (second.tag == der::TagOctetString) {
    der::Element wrapper;

    if (!fields.readOptional(der::contextTag(0, true), wrapper,
                             hasParameters) ||
        !hasParameters)
      return false;

    der::Reader parameterReader(wrapper);

    if (!parameterReader.next(parameters))
      return false;
  }

  return hasParameters &&
         (parameters.tag == der::TagOID ||
          parameters.tag == der::TagSequence) &&
         getKeyCurve(parameters) == crypto::UNKNOWN_CURVE;
}

} // unnamed namespace

namespace {

// The algorithm of the signature: in the signed part of a certificate, and
// again outside of it, where nothing protects it. Both must be the same
// (RFC 5280, 4.1.1.2). The algorithms with RSA have NULL as parameters or
// none (RFC 4055, 2.1).
bool parseSignatureAlgorithm(const der::Element &inner,
                             const der::Element &outer, std::string &oid) {
  if (inner.getEncoding() != outer.getEncoding())
    return false;

  der::Reader reader(outer);
  der::Element type, parameters;
  bool rsa = false;

  if (!reader.read(der::TagOID, type) || !der::parseOID(type, oid))
    return false;

  if (reader.atEnd())
    return true;

  if (!reader.next(parameters) || !reader.atEnd())
    return false;

  getSignatureHash(oid, rsa);
  return !rsa || (parameters.tag == der::TagNull && parameters.size == 0);
}

// The optional version: 0 to 2 for X.509 v1 to v3.
bool checkVersion(const der::Element &wrapper) {
  der::Reader reader(wrapper);
  der::Element element;
  int64_t version = 0;
  return reader.read(der::TagInteger, element) && reader.atEnd() &&
         der::parseInteger(element, version) && version >= 0 && version <= 2;
}

} // unnamed namespace

std::string getCommonName(const util::Bytes &name) {
  der::Reader reader(name);
  der::Element sequence;
  std::map<std::string, std::string> attributes;

  if (!reader.read(der::TagSequence, sequence) ||
      !parseName(sequence, attributes))
    return std::string();

  return attributes["CN"];
}

bool parseCertificate(const util::Bytes &data, Certificate &certificate,
                      std::string &error) {
  Certificate result;
  der::Reader top(data);
  der::Element cert, tbs, algorithm, signature;

  if (!top.read(der::TagSequence, cert) || !top.atEnd())
    return fail("invalid certificate", error);

  der::Reader parts(cert);

  if (!parts.read(der::TagSequence, tbs) ||
      !parts.read(der::TagSequence, algorithm) ||
      !parts.read(der::TagBitString, signature) || !parts.atEnd() ||
      signature.size < 1 || signature.content[0] != 0)
    return fail("invalid certificate", error);

  result.der = data;
  result.tbs = tbs.getEncoding();
  result.signature.assign(signature.content + 1,
                          signature.content + signature.size);

  der::Reader fields(tbs);
  der::Element element, serial, issuer, validity, subject, spki;
  bool present = false;

  if (!fields.readOptional(der::contextTag(0, true), element, present) ||
      (present && !checkVersion(element)) ||
      !fields.read(der::TagInteger, serial) ||
      !fields.read(der::TagSequence, element) ||
      !parseSignatureAlgorithm(element, algorithm,
                               result.signatureAlgorithm) ||
      !fields.read(der::TagSequence, issuer) ||
      !fields.read(der::TagSequence, validity) ||
      !fields.read(der::TagSequence, subject) ||
      !fields.read(der::TagSequence, spki))
    return fail("invalid certificate", error);

  result.serial = serial.getContent();
  result.issuer = issuer.getEncoding();
  result.subjectName = subject.getEncoding();

  der::Reader times(validity);
  der::Element notBefore, notAfter;

  if (!times.next(notBefore) || !times.next(notAfter) || !times.atEnd() ||
      !der::parseTime(notBefore, result.notBefore) ||
      !der::parseTime(notAfter, result.notAfter) ||
      !parseName(subject, result.subject) || !parsePublicKey(spki, result))
    return fail("invalid certificate", error);

  result.commonName = result.subject["CN"];

  // issuerUniqueID and subjectUniqueID, which nobody uses, and extensions.
  if (!fields.readOptional(der::contextTag(1, false), element, present) ||
      !fields.readOptional(der::contextTag(2, false), element, present) ||
      !fields.readOptional(der::contextTag(3, true), element, present))
    return fail("invalid certificate", error);

  if (present && !parseExtensions(element, result))
    return fail("invalid certificate extensions", error);

  if (!fields.atEnd())
    return fail("invalid certificate", error);

  certificate = result;
  return true;
}

bool decodeECDSASignature(const util::Bytes &der, crypto::Curve curve,
                          util::Bytes &signature) {
  const size_t size = crypto::getCurveFieldSize(curve);
  der::Reader reader(der);
  der::Element sequence, r, s;
  util::Bytes rBytes, sBytes;

  if (!size || !reader.read(der::TagSequence, sequence) || !reader.atEnd())
    return false;

  der::Reader values(sequence);

  if (!values.read(der::TagInteger, r) || !values.read(der::TagInteger, s) ||
      !der::parseUnsigned(r, rBytes) || !der::parseUnsigned(s, sBytes) ||
      !values.atEnd() || rBytes.size() > size || sBytes.size() > size)
    return false;

  signature.assign(size - rBytes.size(), 0);
  util::append(signature, rBytes);
  signature.insert(signature.end(), size - sBytes.size(), 0);
  util::append(signature, sBytes);
  return true;
}

bool isSignedBy(const Certificate &certificate, const Certificate &issuer,
                std::string &error) {
  bool rsa = false;
  const crypto::HashAlgorithm hash =
      getSignatureHash(certificate.signatureAlgorithm, rsa);

  if (hash == crypto::UNKNOWN_HASH_ALGORITHM)
    return fail("unsupported signature algorithm " +
                    certificate.signatureAlgorithm,
                error);

  if (issuer.subjectName != certificate.issuer)
    return fail("the issuer does not match", error);

  const util::Bytes digest = crypto::hash(hash, certificate.tbs);
  const crypto::Backend &backend = crypto::getBackend();

  if (rsa) {
    if (issuer.keyType != RSA_KEY)
      return fail("the issuer has no RSA key", error);

    return backend.verifyRSA(issuer.rsaKey, hash, digest.data(),
                             digest.size(), certificate.signature, error);
  }

  util::Bytes signature;

  if (issuer.keyType != EC_KEY ||
      !decodeECDSASignature(certificate.signature, issuer.ecKey.curve,
                            signature))
    return fail("invalid ECDSA signature or unsupported issuer key", error);

  return backend.verifyECDSA(issuer.ecKey, hash, digest.data(), digest.size(),
                             signature, error);
}

const Certificate *findIssuer(const Certificate &certificate,
                              const std::vector<Certificate> &candidates) {
  std::vector<const Certificate *> named;

  for (const Certificate &candidate : candidates) {
    if (candidate.subjectName == certificate.issuer)
      named.push_back(&candidate);
  }

  if (named.empty())
    return nullptr;

  // A signature file may bring any number of certificates of one name.
  size_t checks = 0;
  std::string ignored;

  for (size_t i = named.size(); i-- > 0 && named.size() > 1;) {
    if (isSignedBy(certificate, *named[i], ignored))
      return named[i];

    if (++checks == MaxIssuerChecks)
      break;
  }

  return named.back();
}

bool parsePrivateKey(const util::Bytes &data, PrivateKey &key,
                     std::string &error) {
  PrivateKey result;
  der::Reader top(data);
  der::Element sequence;

  if (!top.read(der::TagSequence, sequence) || !top.atEnd())
    return fail("invalid private key", error);

  der::Reader fields(sequence);
  der::Element version, second;

  if (!fields.read(der::TagInteger, version) || !fields.next(second))
    return fail("invalid private key", error);

  bool ok = false;

  if (second.tag == der::TagSequence) {
    // PKCS#8: version, AlgorithmIdentifier, OCTET STRING with the key.
    der::Element parameters, inner;
    std::string oid;
    der::Element privateKey;

    if (parseAlgorithm(second, oid, &parameters) &&
        fields.read(der::TagOctetString, privateKey)) {
      der::Reader innerReader(privateKey.content, privateKey.size);

      if (innerReader.read(der::TagSequence, inner)) {
        if (oid == OIDRSA)
          ok = parsePKCS1(inner, result);
        else if (oid == OIDECPublicKey)
          ok = parseSEC1(inner, &parameters, result);
      }
    }
  } else if (second.tag == der::TagOctetString) {
    ok = parseSEC1(sequence, nullptr, result);
  } else if (second.tag == der::TagInteger) {
    ok = parsePKCS1(sequence, result);
  }

  if (!ok)
    return fail("unsupported private key (RSA, P-256 and P-384 keys are "
                "supported)",
                error);

  key = result;
  return true;
}

bool matches(const PrivateKey &key, const Certificate &certificate) {
  if (key.type != certificate.keyType)
    return false;

  if (key.type == RSA_KEY) {
    util::Bytes a = key.rsa.modulus, b = certificate.rsaKey.modulus;

    while (!a.empty() && !a[0])
      a.erase(a.begin());

    while (!b.empty() && !b[0])
      b.erase(b.begin());

    return a == b;
  }

  crypto::ECPublicKey derived;
  std::string error;
  return crypto::getBackend().deriveECPublicKey(key.ec, derived, error) &&
         derived.x == certificate.ecKey.x && derived.y == certificate.ecKey.y;
}

namespace {

struct PEMBlock {
  std::string label;
  // The value of the DEK-Info header of a block that OpenSSL encrypted in its
  // old form, otherwise empty. 'data' is then encrypted.
  std::string dekInfo;
  util::Bytes data;
};

// Takes the headers "Proc-Type" and "DEK-Info" (RFC 1421, 4.6) off 'body'.
bool readPEMHeaders(std::string &body, std::string &dekInfo,
                    std::string &error) {
  if (body.find("Proc-Type:") == std::string::npos)
    return true;

  size_t pos = 0;
  bool encrypted = false;

  while (pos < body.size()) {
    size_t end = body.find('\n', pos);
    end = end == std::string::npos ? body.size() : end;
    const std::string line = util::trimSpace(body.substr(pos, end - pos));
    const size_t colon = line.find(':');

    if (colon == std::string::npos) {
      // The empty line before the data.
      if (!line.empty())
        break;
    } else {
      const std::string name = line.substr(0, colon);
      const std::string value = util::trimSpace(line.substr(colon + 1));

      if (name == "Proc-Type")
        encrypted = value == "4,ENCRYPTED";
      else if (name == "DEK-Info")
        dekInfo = value;
    }

    pos = end + 1;
  }

  if (!encrypted || dekInfo.empty())
    return fail("unsupported headers in a PEM block", error);

  body.erase(0, pos);
  return true;
}

bool readPEMBlocks(const std::string &text, std::vector<PEMBlock> &blocks,
                   std::string &error) {
  std::vector<PEMBlock> result;
  size_t pos = 0;

  for (;;) {
    const size_t begin = text.find("-----BEGIN ", pos);

    if (begin == std::string::npos)
      break;

    const size_t labelEnd = text.find("-----", begin + 11);

    if (labelEnd == std::string::npos)
      return fail("invalid PEM file", error);

    PEMBlock block;
    block.label = text.substr(begin + 11, labelEnd - begin - 11);
    const std::string endMarker = "-----END " + block.label + "-----";
    const size_t end = text.find(endMarker, labelEnd);

    if (end == std::string::npos)
      return fail("invalid PEM file: no end of " + block.label, error);

    std::string body = text.substr(labelEnd + 5, end - labelEnd - 5);
    std::string bytes;

    if (!readPEMHeaders(body, block.dekInfo, error))
      return false;

    if (!util::decodeBase64(body, bytes))
      return fail("invalid base64 in the PEM block " + block.label, error);

    block.data = util::toBytes(bytes);
    result.push_back(block);
    pos = end + endMarker.size();
  }

  blocks = result;
  return true;
}

bool isKeyLabel(const std::string &label) {
  return label == "PRIVATE KEY" || label == "RSA PRIVATE KEY" ||
         label == "EC PRIVATE KEY" || label == "ENCRYPTED PRIVATE KEY";
}

PKCS12Status readPEM(const std::string &text, const std::string &password,
                     KeyFile &contents, std::string &error) {
  std::vector<PEMBlock> blocks;
  int64_t budget = MaxKeyIterations;

  if (!readPEMBlocks(text, blocks, error))
    return PKCS12_INVALID;

  for (const PEMBlock &block : blocks) {
    if (block.label == "CERTIFICATE") {
      Certificate certificate;

      if (!parseCertificate(block.data, certificate, error))
        return PKCS12_INVALID;

      contents.certificates.push_back(certificate);
      continue;
    }

    if (!isKeyLabel(block.label))
      continue;

    util::Bytes der = block.data;
    PKCS12Status status = PKCS12_OK;
    const bool encrypted =
        !block.dekInfo.empty() || block.label == "ENCRYPTED PRIVATE KEY";

    if (!block.dekInfo.empty())
      status = decryptTraditionalKey(block.dekInfo, block.data, password, der,
                                     error);
    else if (encrypted)
      status = decryptPrivateKey(block.data, password, budget, der, error);

    PrivateKey key;

    if (status == PKCS12_OK && !parsePrivateKey(der, key, error)) {
      if (isUnsupportedKeyType(der)) {
        contents.unsupportedKey = error;
        continue;
      }

      status = PKCS12_INVALID;
    }

    // An encrypted key that cannot be read without a password locks the file,
    // also for an algorithm that is not supported: what is wrong matters only
    // if the key is needed.
    if (status != PKCS12_OK)
      return encrypted && password.empty() ? PKCS12_WRONG_PASSWORD : status;

    contents.keys.push_back(key);
  }

  return PKCS12_OK;
}

} // unnamed namespace

bool parsePEM(const std::string &text,
              std::vector<std::pair<std::string, util::Bytes>> &blocks,
              std::string &error) {
  std::vector<PEMBlock> read;

  if (!readPEMBlocks(text, read, error))
    return false;

  blocks.clear();

  for (const PEMBlock &block : read)
    blocks.push_back(std::make_pair(block.label, block.data));

  return true;
}

std::vector<Certificate> readPEMCertificates(const util::Bytes &file) {
  std::vector<std::pair<std::string, util::Bytes>> blocks;
  std::vector<Certificate> certificates;
  std::string ignored;

  if (!parsePEM(util::toString(file), blocks, ignored))
    return certificates;

  for (const auto &block : blocks) {
    Certificate certificate;

    if (block.first == "CERTIFICATE" &&
        parseCertificate(block.second, certificate, ignored))
      certificates.push_back(certificate);
  }

  return certificates;
}

PKCS12Status readKeyFile(const util::Bytes &file, const std::string &password,
                         KeyFile &contents, std::string &error) {
  KeyFile result;
  const std::string text = util::toString(file);
  Certificate certificate;

  if (text.find("-----BEGIN ") != std::string::npos) {
    const PKCS12Status status = readPEM(text, password, result, error);

    if (status != PKCS12_OK)
      return status;
  } else if (parseCertificate(file, certificate, error)) {
    // Apple's developer site hands out certificates as DER (.cer).
    result.certificates.push_back(certificate);
  } else {
    std::vector<util::Bytes> keys, certificates;
    const PKCS12Status status =
        readPKCS12(file, password, keys, certificates, error);

    if (status != PKCS12_OK)
      return status;

    for (const util::Bytes &der : keys) {
      PrivateKey key;

      if (parsePrivateKey(der, key, error))
        result.keys.push_back(key);
      else if (isUnsupportedKeyType(der))
        result.unsupportedKey = error;
      else
        return PKCS12_INVALID;
    }

    for (const util::Bytes &der : certificates) {
      if (!parseCertificate(der, certificate, error))
        return PKCS12_INVALID;

      result.certificates.push_back(certificate);
    }
  }

  contents.keys.insert(contents.keys.end(), result.keys.begin(),
                       result.keys.end());
  contents.certificates.insert(contents.certificates.end(),
                               result.certificates.begin(),
                               result.certificates.end());

  if (!result.unsupportedKey.empty())
    contents.unsupportedKey = result.unsupportedKey;

  return PKCS12_OK;
}

std::vector<Identity> buildIdentities(const KeyFile &contents) {
  std::vector<Identity> identities;
  std::set<util::Bytes> seen;

  for (const PrivateKey &key : contents.keys) {
    for (const Certificate &certificate : contents.certificates) {
      if (!matches(key, certificate) || !seen.insert(certificate.der).second)
        continue;

      Identity identity;
      identity.key = key;
      identity.chain.push_back(certificate);

      // The issuers as far as the certificates go, up to a self-signed one.
      while (identity.chain.size() < 10 &&
             identity.chain.back().issuer !=
                 identity.chain.back().subjectName) {
        const Certificate *issuer =
            findIssuer(identity.chain.back(), contents.certificates);

        if (!issuer)
          break;

        identity.chain.push_back(*issuer);
      }

      identities.push_back(identity);
    }
  }

  return identities;
}

std::string getFingerprint(const Certificate &certificate) {
  std::string hex = util::toHex(crypto::hash(crypto::SHA1, certificate.der));

  for (char &c : hex)
    c = static_cast<char>(toupper(static_cast<unsigned char>(c)));

  return hex;
}

} // namespace x509
