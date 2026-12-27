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

#include "common/crypto/cms/cms.h"

#include <algorithm>
#include <set>

#include "common/base/plist/plist.h"
#include "common/crypto/crypto.h"
#include "common/crypto/der/der.h"
#include "common/crypto/trust/chain.h"

namespace cms {

namespace {

const char *const OIDSignedData = "1.2.840.113549.1.7.2";
const char *const OIDData = "1.2.840.113549.1.7.1";
const char *const OIDContentType = "1.2.840.113549.1.9.3";
const char *const OIDMessageDigest = "1.2.840.113549.1.9.4";
const char *const OIDSigningTime = "1.2.840.113549.1.9.5";
const char *const OIDCDHashes = "1.2.840.113635.100.9.1";
const char *const OIDCDHashes2 = "1.2.840.113635.100.9.2";
const char *const OIDTimestampToken = "1.2.840.113549.1.9.16.2.14";
const char *const OIDTSTInfo = "1.2.840.113549.1.9.16.1.4";
const char *const OIDTimeStamping = "1.3.6.1.5.5.7.3.8";
const char *const OIDSHA1 = "1.3.14.3.2.26";
const char *const OIDSHA256 = "2.16.840.1.101.3.4.2.1";
const char *const OIDSHA384 = "2.16.840.1.101.3.4.2.2";
const char *const OIDSHA512 = "2.16.840.1.101.3.4.2.3";
const char *const OIDRSAWithSHA1 = "1.2.840.113549.1.1.5";
const char *const OIDRSAWithSHA256 = "1.2.840.113549.1.1.11";
const char *const OIDECDSAWithSHA256 = "1.2.840.10045.4.3.2";
// The policy that Apple's codesign asks for.
const char *const OIDTimestampPolicy = "1.2.3.4.5.6";

bool fail(const std::string &message, std::string &error) {
  error = message;
  return false;
}

const char *getHashOID(uint8_t hashType) {
  // The hash types of CodeDirectories: 1 SHA-1, 2 SHA-256, 3 truncated
  // SHA-256, 4 SHA-384.
  switch (hashType) {
  case 1:
    return OIDSHA1;
  case 2:
  case 3:
    return OIDSHA256;
  case 4:
    return OIDSHA384;
  default:
    return nullptr;
  }
}

// The BER encoding with an indefinite length, which Apple's codesign uses
// for the outer elements of its CMS signatures.
util::Bytes indefinite(uint8_t tag, const util::Bytes &content) {
  util::Bytes out = {tag, 0x80};
  util::append(out, content);
  out.push_back(0);
  out.push_back(0);
  return out;
}

util::Bytes attribute(const char *oid, const util::Bytes &value) {
  return der::sequence({der::oid(oid), der::encode(der::TagSet, value)});
}

util::Bytes attribute(const char *oid, const std::vector<util::Bytes> &values) {
  return der::sequence({der::oid(oid), der::setOf(values)});
}

// The plist of the CDHashes attribute: { cdhashes = [ <20 bytes>, ... ] }.
util::Bytes makeCDHashesPlist(const std::vector<CodeDirectoryHash> &hashes) {
  plist::Value list = plist::makeArray();

  for (const CodeDirectoryHash &entry : hashes)
    list.append(plist::makeData(
        std::string(entry.hash.begin(), entry.hash.begin() + 20)));

  plist::Value root = plist::makeDict();
  root.set("cdhashes", list);
  return util::toBytes(plist::writeXML(root));
}

// The algorithms of one kind of signature. The digest of the content, of
// the signed attributes and of the signature all use 'hash'.
struct Profile {
  crypto::HashAlgorithm hash;
  const char *hashOID;
  const char *rsaSignatureOID;
  const char *ecdsaSignatureOID;
};

const Profile CodeProfile = {crypto::SHA256, OIDSHA256, OIDRSAWithSHA256,
                             OIDECDSAWithSHA256};

// Apple's productsign uses SHA-1 with RSA only.
const Profile PackageProfile = {crypto::SHA1, OIDSHA1, OIDRSAWithSHA1,
                                nullptr};

bool signDigest(const Profile &profile, const x509::PrivateKey &key,
                const util::Bytes &digest, util::Bytes &signature,
                std::string &error) {
  const crypto::Backend &backend = crypto::getBackend();

  if (key.type == x509::RSA_KEY)
    return backend.signRSA(key.rsa, profile.hash, digest.data(),
                           digest.size(), signature, error);

  util::Bytes raw;

  if (!backend.signECDSA(key.ec, profile.hash, digest.data(), digest.size(),
                         raw, error))
    return false;

  const size_t half = raw.size() / 2;
  signature = der::sequence(
      {der::unsignedInteger(util::Bytes(raw.begin(), raw.begin() + half)),
       der::unsignedInteger(util::Bytes(raw.begin() + half, raw.end()))});
  return true;
}

// GeneralizedTime has four digits for the year.
bool checkSigningTime(int64_t time, std::string &error) {
  // 0000-01-01 00:00:00 and 9999-12-31 23:59:59.
  if (time < -62167219200LL || time > 253402300799LL)
    return fail("the signing time is outside the years 0 to 9999", error);

  return true;
}

// The certificates of 'all' from the signer to the root, as far as they
// are there.
std::vector<x509::Certificate> buildChain(
    const x509::Certificate &signer,
    const std::vector<x509::Certificate> &all) {
  std::vector<x509::Certificate> chain(1, signer);

  while (chain.size() < 10 &&
         chain.back().issuer != chain.back().subjectName) {
    const x509::Certificate *issuer = x509::findIssuer(chain.back(), all);

    if (!issuer)
      break;

    chain.push_back(*issuer);
  }

  return chain;
}

crypto::HashAlgorithm getDigestAlgorithm(const std::string &oid) {
  if (oid == OIDSHA256)
    return crypto::SHA256;

  if (oid == OIDSHA1)
    return crypto::SHA1;

  if (oid == OIDSHA384)
    return crypto::SHA384;

  if (oid == OIDSHA512)
    return crypto::SHA512;

  return crypto::UNKNOWN_HASH_ALGORITHM;
}

// Whether 'oid' names a signature of the kind of key: RSA PKCS#1 v1.5
// (rsaEncryption or shaXWithRSAEncryption) or ECDSA (id-ecPublicKey or
// ecdsa-with-SHAx). The hash that it names is not used: the signature
// uses digestAlgorithm, as for OpenSSL.
bool isSignatureAlgorithm(const std::string &oid, x509::KeyType keyType) {
  static const char *const RSA[] = {
      "1.2.840.113549.1.1.1", "1.2.840.113549.1.1.5",
      "1.2.840.113549.1.1.11", "1.2.840.113549.1.1.12",
      "1.2.840.113549.1.1.13"};
  static const char *const ECDSA[] = {
      "1.2.840.10045.2.1", "1.2.840.10045.4.1", "1.2.840.10045.4.3.2",
      "1.2.840.10045.4.3.3", "1.2.840.10045.4.3.4"};
  const char *const(&names)[5] = keyType == x509::RSA_KEY ? RSA : ECDSA;

  for (const char *name : names) {
    if (oid == name)
      return true;
  }

  return false;
}

struct SignerInfo {
  SignerInfo()
      : contentTypeValues(0), messageDigestValues(0), signingTime(0),
        hasSigningTime(false), hasCDHashes(false), hasCDHashes2(false),
        hasTimestampToken(false), hasOtherUnsignedAttributes(false) {}

  // IssuerAndSerialNumber, or the SubjectKeyIdentifier (version 3).
  util::Bytes issuer;
  util::Bytes serial;
  util::Bytes keyIdentifier;
  std::string digestAlgorithm;
  util::Bytes signedAttributes; // the [0] element with its tag; or empty
  std::string signatureAlgorithm;
  util::Bytes signature;
  // The two signed attributes that are always there, and how many values
  // of each were found; an attribute with several values counts as two.
  std::string contentType;
  size_t contentTypeValues;
  util::Bytes messageDigest;
  size_t messageDigestValues;
  int64_t signingTime;
  bool hasSigningTime;
  bool hasCDHashes;
  std::vector<util::Bytes> cdHashes;
  bool hasCDHashes2;
  std::vector<std::pair<std::string, util::Bytes>> cdHashes2;
  bool hasTimestampToken;
  util::Bytes timestampToken;
  bool hasOtherUnsignedAttributes;
};

bool parseAttributes(const der::Element &attributes, SignerInfo &info) {
  der::Reader reader(attributes);

  while (!reader.atEnd()) {
    der::Element attribute, type, values, value;
    std::string oid;

    if (!reader.read(der::TagSequence, attribute))
      return false;

    der::Reader fields(attribute);

    if (!fields.read(der::TagOID, type) || !der::parseOID(type, oid) ||
        !fields.read(der::TagSet, values))
      return false;

    der::Reader valueReader(values);

    if (!valueReader.next(value))
      return false;

    const size_t count = valueReader.atEnd() ? 1 : 2;

    if (oid == OIDContentType) {
      info.contentTypeValues += count;

      if (!der::parseOID(value, info.contentType))
        info.contentType.clear();
    } else if (oid == OIDMessageDigest) {
      info.messageDigestValues += count;

      if (value.tag == der::TagOctetString)
        info.messageDigest = value.getContent();
    } else if (oid == OIDSigningTime) {
      if (!der::parseTime(value, info.signingTime))
        return false;

      info.hasSigningTime = true;
    } else if (oid == OIDCDHashes) {
      // What cannot be read becomes an entry that matches no CDHash.
      plist::Value root;

      if (info.hasCDHashes || count != 1 ||
          value.tag != der::TagOctetString ||
          !plist::parse(std::string(value.content,
                                    value.content + value.size),
                        root))
        info.cdHashes.push_back(util::Bytes());

      info.hasCDHashes = true;

      for (const plist::Value &hash : root["cdhashes"].values)
        info.cdHashes.push_back(util::toBytes(hash.string));
    } else if (oid == OIDCDHashes2) {
      der::Reader entries(values);
      info.hasCDHashes2 = true;

      while (entries.next(value)) {
        der::Reader entry(value);
        der::Element algorithm, hash;
        std::string name;

        if (value.tag == der::TagSequence &&
            entry.read(der::TagOID, algorithm) &&
            der::parseOID(algorithm, name) &&
            entry.read(der::TagOctetString, hash))
          info.cdHashes2.emplace_back(name, hash.getContent());
        else
          info.cdHashes2.emplace_back(std::string(), util::Bytes());
      }
    }
  }

  return true;
}

bool parseUnsignedAttributes(const der::Element &attributes,
                             SignerInfo &info) {
  der::Reader reader(attributes);

  while (!reader.atEnd()) {
    der::Element attribute, type, values, value;
    std::string oid;

    if (!reader.read(der::TagSequence, attribute))
      return false;

    der::Reader fields(attribute);

    if (!fields.read(der::TagOID, type) || !der::parseOID(type, oid) ||
        !fields.read(der::TagSet, values))
      return false;

    der::Reader valueReader(values);

    if (oid == OIDTimestampToken && !info.hasTimestampToken &&
        valueReader.next(value)) {
      info.hasTimestampToken = true;
      info.timestampToken = value.getEncoding();
    } else {
      info.hasOtherUnsignedAttributes = true;
    }
  }

  return true;
}

// A SignerInfo with an IssuerAndSerialNumber or a SubjectKeyIdentifier
// (RFC 5652, 5.3), as Apple's package signatures have; the signed
// attributes are optional.
bool parseSignerInfo(const der::Element &info, SignerInfo &signer) {
  der::Reader fields(info);
  der::Element version, sid, issuer, serial, algorithm, element, signature;
  der::Element algorithmOID, attributes;
  bool present = false;
  uint8_t tag = 0;

  if (!fields.read(der::TagInteger, version) || !fields.peekTag(tag))
    return false;

  if (tag == der::contextTag(0, false)) {
    if (!fields.read(tag, sid) || sid.size == 0)
      return false;

    signer.keyIdentifier = sid.getContent();
  } else if (tag == der::contextTag(0, true)) {
    // Apple's package signatures wrap the identifier in an OCTET STRING,
    // as if the tag were explicit.
    der::Element identifier;

    if (!fields.read(tag, sid))
      return false;

    der::Reader identifierReader(sid);

    if (!identifierReader.read(der::TagOctetString, identifier) ||
        !identifierReader.atEnd() || identifier.size == 0)
      return false;

    signer.keyIdentifier = identifier.getContent();
  } else {
    if (!fields.read(der::TagSequence, sid))
      return false;

    der::Reader identifierReader(sid);

    if (!identifierReader.read(der::TagSequence, issuer) ||
        !identifierReader.read(der::TagInteger, serial))
      return false;

    signer.issuer = issuer.getEncoding();
    signer.serial = serial.getContent();
  }

  if (!fields.read(der::TagSequence, algorithm) ||
      !fields.readOptional(der::contextTag(0, true), attributes, present))
    return false;

  if (present) {
    signer.signedAttributes = attributes.getEncoding();

    if (!parseAttributes(attributes, signer))
      return false;
  }

  if (!fields.read(der::TagSequence, element) ||
      !fields.read(der::TagOctetString, signature))
    return false;

  der::Reader algorithmReader(algorithm);

  if (!algorithmReader.read(der::TagOID, algorithmOID) ||
      !der::parseOID(algorithmOID, signer.digestAlgorithm))
    return false;

  der::Reader signatureAlgorithm(element);

  if (!signatureAlgorithm.read(der::TagOID, algorithmOID) ||
      !der::parseOID(algorithmOID, signer.signatureAlgorithm))
    return false;

  signer.signature = signature.getContent();

  if (fields.readOptional(der::contextTag(1, true), element, present) &&
      present)
    return parseUnsignedAttributes(element, signer);

  return true;
}

// The parts of a ContentInfo with SignedData that codesign uses: the
// certificates, the encapsulated content and the first signer.
struct ParsedSignedData {
  std::vector<x509::Certificate> certificates;
  std::string contentType;
  util::Bytes content;
  bool detached;
  // There is one SignerInfo, and no structure down to the encapsulated
  // content has anything after what RFC 5652 puts there.
  bool exact;
  SignerInfo signer;
};

bool parseContentInfo(const util::Bytes &ber, ParsedSignedData &result,
                      std::string &error) {
  util::Bytes data;

  if (!der::convertBER(ber, data))
    return fail("invalid CMS signature", error);

  der::Reader top(data);
  der::Element contentInfo, type, wrapper, signedData, element;
  std::string oid;

  if (!top.read(der::TagSequence, contentInfo))
    return fail("invalid CMS signature", error);

  der::Reader contentReader(contentInfo);

  if (!contentReader.read(der::TagOID, type) || !der::parseOID(type, oid) ||
      oid != OIDSignedData ||
      !contentReader.read(der::contextTag(0, true), wrapper))
    return fail("the CMS signature is not SignedData", error);

  der::Reader wrapperReader(wrapper);

  if (!wrapperReader.read(der::TagSequence, signedData))
    return fail("invalid CMS signature", error);

  der::Reader fields(signedData);
  der::Element version, digestAlgorithms, encapsulated, certificates, infos;
  der::Element contentType, explicitContent, octets;
  bool present = false;

  if (!fields.read(der::TagInteger, version) ||
      !fields.read(der::TagSet, digestAlgorithms) ||
      !fields.read(der::TagSequence, encapsulated))
    return fail("invalid CMS signature", error);

  der::Reader encapsulatedReader(encapsulated);

  if (!encapsulatedReader.read(der::TagOID, contentType) ||
      !der::parseOID(contentType, result.contentType) ||
      !encapsulatedReader.readOptional(der::contextTag(0, true),
                                       explicitContent, present))
    return fail("invalid CMS signature", error);

  result.detached = !present && encapsulatedReader.atEnd();

  result.exact = top.atEnd() && contentReader.atEnd() &&
                 wrapperReader.atEnd() && encapsulatedReader.atEnd();

  if (present) {
    der::Reader octetReader(explicitContent);

    // Apple's tools write one string; BER also allows parts.
    if (!octetReader.next(octets) ||
        !der::readOctets(octets, der::TagOctetString, result.content))
      return fail("invalid CMS signature", error);

    result.exact = result.exact && octetReader.atEnd();
  }

  if (!fields.readOptional(der::contextTag(0, true), certificates, present))
    return fail("invalid CMS signature", error);

  if (present) {
    der::Reader certificateReader(certificates);

    while (!certificateReader.atEnd()) {
      x509::Certificate certificate;

      if (!certificateReader.next(element) ||
          !x509::parseCertificate(element.getEncoding(), certificate, error))
        return fail("invalid certificate in the CMS signature", error);

      result.certificates.push_back(certificate);
    }
  }

  // Revocation information ([1]) is skipped.
  if (!fields.readOptional(der::contextTag(1, true), element, present) ||
      !fields.read(der::TagSet, infos))
    return fail("invalid CMS signature", error);

  der::Reader infoReader(infos);
  der::Element info;

  if (!infoReader.read(der::TagSequence, info))
    return fail("the CMS signature has no signer", error);

  if (!parseSignerInfo(info, result.signer))
    return fail("invalid signer in the CMS signature", error);

  result.exact = result.exact && infoReader.atEnd() && fields.atEnd();

  return true;
}

// The certificate of the signer and its issuers; empty if the signer's is
// not there.
std::vector<x509::Certificate> findChain(const ParsedSignedData &data) {
  for (const x509::Certificate &certificate : data.certificates) {
    const bool byKey =
        !data.signer.keyIdentifier.empty() &&
        certificate.subjectKeyIdentifier == data.signer.keyIdentifier;
    const bool byName = data.signer.keyIdentifier.empty() &&
                        certificate.issuer == data.signer.issuer &&
                        certificate.serial == data.signer.serial;

    if (byKey || byName)
      return buildChain(certificate, data.certificates);
  }

  return std::vector<x509::Certificate>();
}

// Signed attributes must have the content type, which must be that of the
// content, and the message digest, each once and with one value (RFC 5652,
// 5.3, 11.1 and 11.2). checkSignature() compares the message digest.
bool checkSignedAttributes(const ParsedSignedData &data, std::string &error) {
  const SignerInfo &signer = data.signer;

  if (signer.contentTypeValues != 1 ||
      signer.contentType != data.contentType)
    return fail("missing, repeated or wrong content type in the signed "
                "attributes of the CMS signature",
                error);

  if (signer.messageDigestValues != 1)
    return fail("missing or repeated message digest in the signed "
                "attributes of the CMS signature",
                error);

  return true;
}

// Checks the signature of 'signer' made with the key of 'leaf': over the
// signed attributes with the message digest of 'content', or over
// 'content' itself if there are no signed attributes.
bool checkSignature(const SignerInfo &signer, const x509::Certificate &leaf,
                    const util::Bytes &content, const char *contentName,
                    std::string &error) {
  const crypto::HashAlgorithm digestAlgorithm =
      getDigestAlgorithm(signer.digestAlgorithm);

  if (digestAlgorithm == crypto::UNKNOWN_HASH_ALGORITHM)
    return fail("unsupported digest algorithm in the CMS signature", error);

  util::Bytes digest;

  if (signer.signedAttributes.empty()) {
    digest = crypto::hash(digestAlgorithm, content);
  } else {
    if (signer.messageDigest != crypto::hash(digestAlgorithm, content))
      return fail(std::string("the CMS signature does not match the ") +
                      contentName,
                  error);

    // The signed attributes are [0] IMPLICIT in the SignerInfo; the
    // signature covers them with the tag of a SET.
    util::Bytes attributes = signer.signedAttributes;
    attributes[0] = der::TagSet;
    digest = crypto::hash(digestAlgorithm, attributes);
  }

  // The signature does not cover signatureAlgorithm, so it could be
  // changed without this check.
  if (leaf.keyType != x509::UNKNOWN_KEY_TYPE &&
      !isSignatureAlgorithm(signer.signatureAlgorithm, leaf.keyType))
    return fail("unsupported signature algorithm " +
                    signer.signatureAlgorithm + " in the CMS signature",
                error);

  const crypto::Backend &backend = crypto::getBackend();
  bool valid = false;

  if (leaf.keyType == x509::RSA_KEY) {
    valid = backend.verifyRSA(leaf.rsaKey, digestAlgorithm, digest.data(),
                              digest.size(), signer.signature, error);
  } else if (leaf.keyType == x509::EC_KEY) {
    util::Bytes raw;
    valid = x509::decodeECDSASignature(signer.signature, leaf.ecKey.curve,
                                       raw) &&
            backend.verifyECDSA(leaf.ecKey, digestAlgorithm, digest.data(),
                                digest.size(), raw, error);
  }

  if (!valid)
    return fail("the CMS signature is not valid", error);

  return true;
}

bool checkChain(const std::vector<x509::Certificate> &chain,
                std::string &error) {
  for (size_t i = 0; i + 1 < chain.size(); ++i) {
    if (!x509::isSignedBy(chain[i], chain[i + 1], error))
      return fail("certificate " + std::to_string(i) +
                      " of the chain is not signed by its issuer",
                  error);
  }

  return true;
}

// Checks the chain of a time-stamp authority without its validity, up to a
// certificate of the token whose issuer is not there: most authorities
// omit their root.
bool checkTimestampChain(const x509::Certificate &authority,
                         const std::vector<x509::Certificate> &certificates,
                         std::vector<x509::Certificate> &path,
                         std::string &error) {
  trust::Policy policy;
  policy.extendedKeyUsage = OIDTimeStamping;
  policy.signerKeyUsage =
      x509::KeyUsageDigitalSignature | x509::KeyUsageContentCommitment;
  policy.allowCASigner = true;
  policy.ignoreValidity = true;
  std::vector<util::Bytes> anchors;
  std::set<util::Bytes> names;

  for (const x509::Certificate &certificate : certificates)
    names.insert(certificate.subjectName);

  // By name only: checking the signature of each certificate with the key of
  // each possible issuer takes too long for a token with many of them.
  for (const x509::Certificate &certificate : certificates) {
    if (certificate.issuer == certificate.subjectName ||
        !names.count(certificate.issuer))
      anchors.push_back(certificate.der);
  }

  return trust::verifyChain(authority, certificates, anchors, policy, path,
                            error);
}

// The fields of a TSTInfo (RFC 3161, 2.4.2) that are checked.
struct TSTInfo {
  TSTInfo() : time(0), hasNonce(false) {}

  std::string imprintAlgorithm; // OID
  util::Bytes imprint;
  int64_t time;
  bool hasNonce;
  util::Bytes nonce; // unsigned without leading zeros
};

// The extensions of a TSTInfo, [1] IMPLICIT Extensions. None is known, so
// none may be critical.
bool checkTSTExtensions(const der::Element &extensions) {
  der::Reader reader(extensions);

  while (!reader.atEnd()) {
    der::Element extension, oid, critical, value;
    bool present = false;

    if (!reader.read(der::TagSequence, extension))
      return false;

    der::Reader fields(extension);

    if (!fields.read(der::TagOID, oid) ||
        !fields.readOptional(der::TagBoolean, critical, present) ||
        (present && (critical.size != 1 || critical.content[0] != 0)) ||
        !fields.read(der::TagOctetString, value) || !fields.atEnd())
      return false;
  }

  return true;
}

// TSTInfo: version 1, policy, messageImprint, serialNumber, genTime,
// accuracy, ordering, nonce, tsa, extensions. Fractions of seconds are
// dropped.
bool parseTSTInfo(const util::Bytes &der, TSTInfo &info) {
  der::Reader top(der);
  der::Element sequence, version, policy, imprint, serial, time, element;
  der::Element algorithm, algorithmOID, hash;
  bool present = false;
  int64_t versionNumber = 0;

  if (!top.read(der::TagSequence, sequence) || !top.atEnd())
    return false;

  der::Reader fields(sequence);

  if (!fields.read(der::TagInteger, version) ||
      !der::parseInteger(version, versionNumber) || versionNumber != 1 ||
      !fields.read(der::TagOID, policy) ||
      !fields.read(der::TagSequence, imprint) ||
      !fields.read(der::TagInteger, serial) ||
      !fields.read(der::TagGeneralizedTime, time))
    return false;

  der::Reader imprintReader(imprint);

  if (!imprintReader.read(der::TagSequence, algorithm) ||
      !imprintReader.read(der::TagOctetString, hash))
    return false;

  der::Reader algorithmReader(algorithm);

  if (!algorithmReader.read(der::TagOID, algorithmOID) ||
      !der::parseOID(algorithmOID, info.imprintAlgorithm))
    return false;

  info.imprint = hash.getContent();

  // "YYYYMMDDHHMMSS.fffZ" without the fraction.
  std::string text(time.content, time.content + time.size);
  const size_t dot = text.find('.');

  if (dot != std::string::npos && !text.empty() && text.back() == 'Z') {
    const std::string fraction = text.substr(dot + 1, text.size() - dot - 2);

    if (fraction.empty() ||
        fraction.find_first_not_of("0123456789") != std::string::npos)
      return false;

    text = text.substr(0, dot) + "Z";
  }

  const util::Bytes encoded = der::encode(der::TagGeneralizedTime,
                                          util::toBytes(text));
  der::Reader timeReader(encoded);

  if (!timeReader.next(element) || !der::parseTime(element, info.time))
    return false;

  if (!fields.readOptional(der::TagSequence, element, present) ||
      !fields.readOptional(der::TagBoolean, element, present) ||
      !fields.readOptional(der::TagInteger, element, present))
    return false;

  info.hasNonce = present;

  if (present && !der::parseUnsigned(element, info.nonce))
    return false;

  if (!fields.readOptional(der::contextTag(0, true), element, present) ||
      !fields.readOptional(der::contextTag(1, true), element, present) ||
      (present && !checkTSTExtensions(element)))
    return false;

  return fields.atEnd();
}

// The time of a time-stamp token, without checking it; 0 if it cannot be
// read.
int64_t readTimestampTime(const util::Bytes &token) {
  ParsedSignedData data;
  TSTInfo info;
  std::string error;

  if (!parseContentInfo(token, data, error) ||
      data.contentType != OIDTSTInfo || !parseTSTInfo(data.content, info))
    return 0;

  return info.time;
}

bool isDetachedData(const ParsedSignedData &data) {
  return data.detached && data.contentType == OIDData;
}

bool parseSignedData(const util::Bytes &ber, SignedData &result,
                     SignerInfo &signer, std::string &error) {
  ParsedSignedData data;

  if (!parseContentInfo(ber, data, error))
    return false;

  signer = data.signer;
  result.certificates = data.certificates;
  result.signingTime = signer.signingTime;
  result.hasSigningTime = signer.hasSigningTime;
  result.timestamp = signer.hasTimestampToken
                         ? readTimestampTime(signer.timestampToken)
                         : 0;
  result.hasCDHashes = signer.hasCDHashes;
  result.cdHashes = signer.cdHashes;
  result.hasCDHashes2 = signer.hasCDHashes2;
  result.cdHashes2 = signer.cdHashes2;
  result.detached = data.detached;
  result.hasSignedAttributes = !signer.signedAttributes.empty();
  std::string reason;
  result.strict =
      isDetachedData(data) && checkSignedAttributes(data, reason);
  result.chain = findChain(data);

  if (result.chain.empty())
    return fail("the certificate of the signer is not in the CMS signature",
                error);

  return true;
}

// Signs the SET of signed attributes and builds the SignerInfo around the
// signature: the version, the issuer and serial of the leaf, the digest
// algorithm, the attributes as [0] IMPLICIT, the signature algorithm and
// value, and with 'timestamper' the token as the unsigned attribute.
bool makeSignerInfo(const Profile &profile, const x509::Identity &identity,
                    const util::Bytes &signedAttributes,
                    const Timestamper &timestamper, util::Bytes &signerInfo,
                    std::string &error) {
  const x509::Certificate &leaf = identity.chain.front();
  util::Bytes signature;

  if (!signDigest(profile, identity.key,
                  crypto::hash(profile.hash, signedAttributes), signature,
                  error))
    return false;

  // The signed attributes are [0] IMPLICIT in the SignerInfo; the
  // signature covers them with the tag of a SET.
  util::Bytes implicitAttributes = signedAttributes;
  implicitAttributes[0] = der::contextTag(0, /*constructed=*/true);

  const util::Bytes signatureAlgorithm =
      identity.key.type == x509::RSA_KEY
          ? der::sequence({der::oid(profile.rsaSignatureOID), der::null()})
          : der::sequence({der::oid(profile.ecdsaSignatureOID)});
  std::vector<util::Bytes> signerFields = {
      der::integer(1),
      der::sequence({util::Bytes(leaf.issuer),
                     der::encode(der::TagInteger, leaf.serial)}),
      der::sequence({der::oid(profile.hashOID), der::null()}),
      implicitAttributes,
      signatureAlgorithm,
      der::octetString(signature),
  };

  if (timestamper) {
    util::Bytes token;

    if (!timestamper(signature, token, error))
      return false;

    signerFields.push_back(
        der::encode(der::contextTag(1, /*constructed=*/true),
                    attribute(OIDTimestampToken, token)));
  }

  signerInfo = der::sequence(signerFields);
  return true;
}

// The layout of Apple's tools: the certificates as a SET OF in DER order
// and indefinite lengths for ContentInfo, its [0], SignedData and the empty
// encapsulated content.
util::Bytes makeContentInfo(const Profile &profile,
                            const x509::Identity &identity,
                            const util::Bytes &signerInfo) {
  std::vector<util::Bytes> chain;

  for (const x509::Certificate &certificate : identity.chain)
    chain.push_back(certificate.der);

  util::Bytes certificates = der::setOf(chain);
  certificates[0] = der::contextTag(0, /*constructed=*/true);

  util::Bytes signedData = der::integer(1);
  util::append(signedData,
               der::encode(der::TagSet,
                           der::sequence({der::oid(profile.hashOID),
                                          der::null()})));
  util::append(signedData, indefinite(der::TagSequence, der::oid(OIDData)));
  util::append(signedData, certificates);
  util::append(signedData, der::encode(der::TagSet, signerInfo));

  util::Bytes contentInfo = der::oid(OIDSignedData);
  util::append(contentInfo,
               indefinite(der::contextTag(0, true),
                          indefinite(der::TagSequence, signedData)));
  return indefinite(der::TagSequence, contentInfo);
}

} // unnamed namespace

bool sign(const x509::Identity &identity, const util::Bytes &content,
          const std::vector<CodeDirectoryHash> &hashes, int64_t signingTime,
          util::Bytes &der, std::string &error,
          const Timestamper &timestamper) {
  if (identity.chain.empty())
    return fail("the identity has no certificate", error);

  if (!checkSigningTime(signingTime, error))
    return false;

  std::vector<util::Bytes> hashes2;

  for (const CodeDirectoryHash &entry : hashes) {
    const char *oid = getHashOID(entry.hashType);

    if (!oid || entry.hash.size() < 20)
      return fail("unsupported CodeDirectory hash", error);

    hashes2.push_back(der::sequence({der::oid(oid),
                                     der::octetString(entry.hash)}));
  }

  const util::Bytes signedAttributes = der::setOf({
      attribute(OIDContentType, der::oid(OIDData)),
      attribute(OIDSigningTime, der::time(signingTime)),
      attribute(OIDMessageDigest,
                der::octetString(crypto::hash(CodeProfile.hash, content))),
      attribute(OIDCDHashes, der::octetString(makeCDHashesPlist(hashes))),
      attribute(OIDCDHashes2, hashes2),
  });
  util::Bytes signerInfo;

  if (!makeSignerInfo(CodeProfile, identity, signedAttributes, timestamper,
                      signerInfo, error))
    return false;

  der = makeContentInfo(CodeProfile, identity, signerInfo);
  return true;
}

bool signPackage(const x509::Identity &identity, const util::Bytes &content,
                 int64_t signingTime, util::Bytes &der, std::string &error,
                 const Timestamper &timestamper) {
  if (identity.chain.empty())
    return fail("the identity has no certificate", error);

  if (identity.key.type != x509::RSA_KEY)
    return fail("package signatures need an RSA key", error);

  if (!checkSigningTime(signingTime, error))
    return false;

  const util::Bytes signedAttributes = der::setOf({
      attribute(OIDContentType, der::oid(OIDData)),
      attribute(OIDSigningTime, der::time(signingTime)),
      attribute(OIDMessageDigest,
                der::octetString(crypto::hash(PackageProfile.hash, content))),
  });
  util::Bytes signerInfo;

  if (!makeSignerInfo(PackageProfile, identity, signedAttributes,
                      timestamper, signerInfo, error))
    return false;

  der = makeContentInfo(PackageProfile, identity, signerInfo);
  return true;
}

bool parse(const util::Bytes &der, SignedData &data, std::string &error) {
  SignedData result;
  SignerInfo signer;

  if (!parseSignedData(der, result, signer, error))
    return false;

  data = result;
  return true;
}

bool verify(const util::Bytes &der, const util::Bytes &content,
            SignedData &data, std::string &error) {
  SignedData result;
  SignerInfo signer;

  if (!parseSignedData(der, result, signer, error) ||
      !checkSignature(signer, result.chain.front(), content, "CodeDirectory",
                      error) ||
      !checkChain(result.chain, error))
    return false;

  // Apple's codesign expects no unsigned attribute but the token.
  if (signer.hasOtherUnsignedAttributes)
    return fail("unknown unsigned attribute in the CMS signature", error);

  if (signer.hasTimestampToken) {
    TimestampToken token;

    if (verifyTimestampToken(signer.timestampToken, signer.signature,
                             util::Bytes(), token,
                             error) != TIMESTAMP_VALID) {
      error = "invalid time-stamp token: " + error;
      return false;
    }

    result.timestamp = token.time;
    result.timestampChain = token.chain;
  }

  result.digestAlgorithm = getDigestAlgorithm(signer.digestAlgorithm);
  result.signature = signer.signature;
  data = result;
  return true;
}

bool verifyContent(const util::Bytes &der, SignedData &data,
                   util::Bytes &content, std::string &error) {
  ParsedSignedData parsed;

  if (!parseContentInfo(der, parsed, error))
    return false;

  if (parsed.detached || parsed.contentType != OIDData)
    return fail("the CMS signature does not contain data", error);

  if (!parsed.exact)
    return fail("the CMS signature does not have exactly one signer and one "
                "content",
                error);

  if (!parsed.signer.signedAttributes.empty() &&
      !checkSignedAttributes(parsed, error))
    return false;

  SignedData result;
  result.chain = findChain(parsed);

  if (result.chain.empty())
    return fail("missing signer certificate in the CMS signature", error);

  if (!checkSignature(parsed.signer, result.chain.front(), parsed.content,
                      "content", error))
    return false;

  result.certificates = parsed.certificates;
  data = result;
  content = parsed.content;
  return true;
}

bool checkCDHashes(const SignedData &data,
                   std::vector<CodeDirectoryHash> hashes) {
  // The property list has the order of the hash types, whatever the order
  // of the CodeDirectories.
  std::stable_sort(hashes.begin(), hashes.end(),
                   [](const CodeDirectoryHash &a, const CodeDirectoryHash &b) {
                     return a.hashType < b.hashType;
                   });

  if ((data.hasCDHashes && data.cdHashes.size() != hashes.size()) ||
      (data.hasCDHashes2 && data.cdHashes2.size() != hashes.size()))
    return false;

  for (size_t i = 0; i < hashes.size(); ++i) {
    const util::Bytes &hash = hashes[i].hash;
    const char *oid = getHashOID(hashes[i].hashType);

    if (!oid || hash.size() < 20)
      return false;

    if (data.hasCDHashes &&
        data.cdHashes[i] != util::Bytes(hash.begin(), hash.begin() + 20))
      return false;

    if (data.hasCDHashes2 &&
        std::find(data.cdHashes2.begin(), data.cdHashes2.end(),
                  std::make_pair(std::string(oid), hash)) ==
            data.cdHashes2.end())
      return false;
  }

  return true;
}

bool verifyDirect(const util::Bytes &der, const util::Bytes &content,
                  SignedData &data, std::string &error) {
  ParsedSignedData parsed;

  if (!parseContentInfo(der, parsed, error))
    return false;

  if (!isDetachedData(parsed) ||
      parsed.signer.hasOtherUnsignedAttributes ||
      parsed.signer.hasTimestampToken)
    return fail("expected a detached CMS signature without unsigned "
                "attributes",
                error);

  if (!parsed.signer.signedAttributes.empty() &&
      !checkSignedAttributes(parsed, error))
    return false;

  SignedData result;
  result.chain = findChain(parsed);

  if (result.chain.empty())
    return fail("missing signer certificate in the CMS signature", error);

  if (!checkSignature(parsed.signer, result.chain.front(), content,
                      "CodeDirectory", error))
    return false;

  result.certificates = parsed.certificates;
  data = result;
  return true;
}

util::Bytes makeTimestampRequest(const util::Bytes &signature,
                                 const util::Bytes &nonce,
                                 crypto::HashAlgorithm imprint,
                                 bool withPolicy) {
  return der::sequence({
      der::integer(1),
      der::sequence({der::sequence({der::oid(imprint == crypto::SHA1
                                                 ? OIDSHA1
                                                 : OIDSHA256),
                                    der::null()}),
                     der::octetString(crypto::hash(
                         imprint == crypto::SHA1 ? crypto::SHA1
                                                 : crypto::SHA256,
                         signature))}),
      withPolicy ? der::oid(OIDTimestampPolicy) : util::Bytes(),
      der::unsignedInteger(nonce),
      der::boolean(true),
  });
}

bool parseTimestampResponse(const util::Bytes &der, int64_t &status,
                            util::Bytes &token) {
  der::Reader top(der);
  der::Element response, statusInfo, value, element;

  if (!top.read(der::TagSequence, response) || !top.atEnd())
    return false;

  der::Reader fields(response);

  if (!fields.read(der::TagSequence, statusInfo))
    return false;

  der::Reader statusFields(statusInfo);

  if (!statusFields.read(der::TagInteger, value) ||
      !der::parseInteger(value, status))
    return false;

  token.clear();

  if (fields.atEnd())
    return true;

  if (!fields.read(der::TagSequence, element) || !fields.atEnd())
    return false;

  token = element.getEncoding();
  return true;
}

TimestampStatus verifyTimestampToken(const util::Bytes &token,
                                     const util::Bytes &signature,
                                     const util::Bytes &nonce,
                                     TimestampToken &result,
                                     std::string &error) {
  ParsedSignedData data;
  TSTInfo info;

  if (!parseContentInfo(token, data, error) ||
      data.contentType != OIDTSTInfo || !parseTSTInfo(data.content, info)) {
    error = "the time-stamp token cannot be read";
    return TIMESTAMP_MALFORMED;
  }

  const std::vector<x509::Certificate> chain = findChain(data);

  if (chain.empty()) {
    error = "the certificate of the time-stamp authority is missing";
    return TIMESTAMP_BAD_SIGNATURE;
  }

  if (getDigestAlgorithm(data.signer.digestAlgorithm) ==
      crypto::UNKNOWN_HASH_ALGORITHM) {
    error = "unsupported digest algorithm of the time-stamp authority";
    return TIMESTAMP_BAD_ALGORITHM;
  }

  if (!checkSignature(data.signer, chain.front(), data.content,
                      "CodeDirectory", error)) {
    error = "the signature of the time-stamp authority is not valid";
    return TIMESTAMP_BAD_SIGNATURE;
  }

  // RFC 5652, 5.3: the attributes tie the signature to the content type.
  if (!checkSignedAttributes(data, error))
    return TIMESTAMP_BAD_SIGNATURE;

  std::vector<x509::Certificate> path;

  if (!checkTimestampChain(chain.front(), data.certificates, path, error))
    return TIMESTAMP_UNTRUSTED;

  // The nonce of the token has no leading zeros (DER integers do not).
  util::Bytes expected = nonce;

  while (!expected.empty() && expected.front() == 0)
    expected.erase(expected.begin());

  if (!nonce.empty() && (!info.hasNonce || info.nonce != expected)) {
    error = "the nonce of the time-stamp token does not match";
    return TIMESTAMP_WRONG_NONCE;
  }

  for (const x509::Certificate &certificate : path) {
    if (info.time < certificate.notBefore ||
        info.time > certificate.notAfter) {
      error = "the time-stamp is outside the validity of the certificates of "
              "the time-stamp authority";
      return TIMESTAMP_BAD_TIME;
    }
  }

  const crypto::HashAlgorithm algorithm =
      getDigestAlgorithm(info.imprintAlgorithm);

  if (algorithm != crypto::SHA1 && algorithm != crypto::SHA256) {
    error = "unsupported hash algorithm in the time-stamp token";
    return TIMESTAMP_BAD_ALGORITHM;
  }

  if (info.imprint != crypto::hash(algorithm, signature)) {
    error = "the time-stamp token is not for this signature";
    return TIMESTAMP_WRONG_IMPRINT;
  }

  result.time = info.time;
  result.chain = path;
  return TIMESTAMP_VALID;
}

} // namespace cms
