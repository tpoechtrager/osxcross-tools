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

#include "cms/cms.h"

#include "crypto/crypto.h"
#include "der/der.h"
#include "plist/plist.h"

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
const char *const OIDSHA1 = "1.3.14.3.2.26";
const char *const OIDSHA256 = "2.16.840.1.101.3.4.2.1";
const char *const OIDSHA384 = "2.16.840.1.101.3.4.2.2";
const char *const OIDRSAWithSHA256 = "1.2.840.113549.1.1.11";
const char *const OIDECDSAWithSHA256 = "1.2.840.10045.4.3.2";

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

bool signDigest(const x509::PrivateKey &key, const util::Bytes &digest,
                util::Bytes &signature, std::string &error) {
  const crypto::Backend &backend = crypto::getBackend();

  if (key.type == x509::RSA_KEY)
    return backend.signRSA(key.rsa, crypto::SHA256, digest.data(),
                           digest.size(), signature, error);

  util::Bytes raw;

  if (!backend.signECDSA(key.ec, crypto::SHA256, digest.data(),
                         digest.size(), raw, error))
    return false;

  const size_t half = raw.size() / 2;
  signature = der::sequence(
      {der::unsignedInteger(util::Bytes(raw.begin(), raw.begin() + half)),
       der::unsignedInteger(util::Bytes(raw.begin() + half, raw.end()))});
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
    const x509::Certificate *issuer = nullptr;

    for (const x509::Certificate &certificate : all) {
      if (certificate.subjectName == chain.back().issuer)
        issuer = &certificate;
    }

    if (!issuer)
      break;

    chain.push_back(*issuer);
  }

  return chain;
}

struct SignerInfo {
  util::Bytes issuer;
  util::Bytes serial;
  std::string digestAlgorithm;
  util::Bytes signedAttributes; // the [0] element with its tag
  std::string signatureAlgorithm;
  util::Bytes signature;
  util::Bytes messageDigest;
  int64_t signingTime;
  std::vector<util::Bytes> cdHashes;
  int64_t timestamp;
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

    if (oid == OIDMessageDigest && value.tag == der::TagOctetString) {
      info.messageDigest = value.getContent();
    } else if (oid == OIDSigningTime) {
      if (!der::parseTime(value, info.signingTime))
        return false;
    } else if (oid == OIDCDHashes && value.tag == der::TagOctetString) {
      plist::Value root;

      if (plist::parse(std::string(value.content,
                                   value.content + value.size),
                       root)) {
        for (const plist::Value &hash : root["cdhashes"].values)
          info.cdHashes.push_back(util::toBytes(hash.string));
      }
    }
  }

  return true;
}

// The genTime of a TimeStampToken (RFC 3161, 2.4.2): SignedData with a
// TSTInfo as its content. Fractions of seconds are dropped.
bool parseTimestampToken(const der::Element &token, int64_t &time) {
  der::Reader contentInfo(token);
  der::Element type, wrapper, signedData, version, algorithms, content;
  der::Element contentType, explicitContent, octets, info, field;

  if (token.tag != der::TagSequence ||
      !contentInfo.read(der::TagOID, type) ||
      !contentInfo.read(der::contextTag(0, true), wrapper))
    return false;

  der::Reader wrapperReader(wrapper);

  if (!wrapperReader.read(der::TagSequence, signedData))
    return false;

  der::Reader fields(signedData);

  if (!fields.read(der::TagInteger, version) ||
      !fields.read(der::TagSet, algorithms) ||
      !fields.read(der::TagSequence, content))
    return false;

  der::Reader contentReader(content);

  if (!contentReader.read(der::TagOID, contentType) ||
      !contentReader.read(der::contextTag(0, true), explicitContent))
    return false;

  der::Reader octetReader(explicitContent);

  if (!octetReader.read(der::TagOctetString, octets))
    return false;

  // TSTInfo: version, policy, messageImprint, serialNumber, genTime.
  der::Reader infoReader(octets.content, octets.size);

  if (!infoReader.read(der::TagSequence, info))
    return false;

  der::Reader infoFields(info);

  for (uint8_t tag : {der::TagInteger, der::TagOID, der::TagSequence,
                      der::TagInteger}) {
    if (!infoFields.read(tag, field))
      return false;
  }

  if (!infoFields.read(der::TagGeneralizedTime, field))
    return false;

  std::string text(field.content, field.content + field.size);
  const size_t dot = text.find('.');

  if (dot != std::string::npos && !text.empty() && text.back() == 'Z')
    text = text.substr(0, dot) + "Z";

  const util::Bytes encoded = der::encode(der::TagGeneralizedTime,
                                          util::toBytes(text));
  der::Reader timeReader(encoded);
  return timeReader.next(field) && der::parseTime(field, time);
}

// The unsigned attributes of the signer: only the time-stamp token
// (1.2.840.113549.1.9.16.2.14) is read.
void parseUnsignedAttributes(const der::Element &attributes,
                             SignerInfo &info) {
  der::Reader reader(attributes);
  der::Element attribute, type, values, value;

  while (reader.next(attribute) && attribute.tag == der::TagSequence) {
    der::Reader fields(attribute);
    std::string oid;

    if (!fields.read(der::TagOID, type) || !der::parseOID(type, oid) ||
        !fields.read(der::TagSet, values))
      return;

    der::Reader valueReader(values);

    if (oid == OIDTimestampToken && valueReader.next(value))
      parseTimestampToken(value, info.timestamp);
  }
}

bool parseSignedData(const util::Bytes &ber, SignedData &result,
                     SignerInfo &signer, std::string &error) {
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
  bool present = false;

  if (!fields.read(der::TagInteger, version) ||
      !fields.read(der::TagSet, digestAlgorithms) ||
      !fields.read(der::TagSequence, encapsulated) ||
      !fields.readOptional(der::contextTag(0, true), certificates, present))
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
  der::Element info, sid, issuer, serial, algorithm, attributes, signature;

  if (!infoReader.read(der::TagSequence, info))
    return fail("the CMS signature has no signer", error);

  der::Reader infoFields(info);

  if (!infoFields.read(der::TagInteger, version) ||
      !infoFields.read(der::TagSequence, sid))
    return fail("unsupported signer in the CMS signature", error);

  der::Reader sidReader(sid);

  if (!sidReader.read(der::TagSequence, issuer) ||
      !sidReader.read(der::TagInteger, serial) ||
      !infoFields.read(der::TagSequence, algorithm) ||
      !infoFields.read(der::contextTag(0, true), attributes) ||
      !infoFields.read(der::TagSequence, element) ||
      !infoFields.read(der::TagOctetString, signature))
    return fail("invalid signer in the CMS signature", error);

  der::Reader algorithmReader(algorithm);
  der::Element algorithmOID;

  if (!algorithmReader.read(der::TagOID, algorithmOID) ||
      !der::parseOID(algorithmOID, signer.digestAlgorithm))
    return fail("invalid signer in the CMS signature", error);

  der::Reader signatureAlgorithm(element);

  if (!signatureAlgorithm.read(der::TagOID, algorithmOID) ||
      !der::parseOID(algorithmOID, signer.signatureAlgorithm))
    return fail("invalid signer in the CMS signature", error);

  signer.issuer = issuer.getEncoding();
  signer.serial = serial.getContent();
  signer.signedAttributes = attributes.getEncoding();
  signer.signature = signature.getContent();
  signer.signingTime = 0;
  signer.timestamp = 0;

  if (!parseAttributes(attributes, signer))
    return fail("invalid signed attributes in the CMS signature", error);

  if (infoFields.readOptional(der::contextTag(1, true), element, present) &&
      present)
    parseUnsignedAttributes(element, signer);

  result.signingTime = signer.signingTime;
  result.timestamp = signer.timestamp;
  result.cdHashes = signer.cdHashes;

  for (const x509::Certificate &certificate : result.certificates) {
    if (certificate.issuer == signer.issuer &&
        certificate.serial == signer.serial)
      result.chain = buildChain(certificate, result.certificates);
  }

  if (result.chain.empty())
    return fail("the certificate of the signer is not in the CMS signature",
                error);

  return true;
}

} // unnamed namespace

bool sign(const x509::Identity &identity, const util::Bytes &content,
          const std::vector<CodeDirectoryHash> &hashes, int64_t signingTime,
          util::Bytes &der, std::string &error) {
  if (identity.chain.empty())
    return fail("the identity has no certificate", error);

  const x509::Certificate &leaf = identity.chain.front();
  std::vector<util::Bytes> hashes2;

  for (const CodeDirectoryHash &entry : hashes) {
    const char *oid = getHashOID(entry.hashType);

    if (!oid || entry.hash.size() < 20)
      return fail("unsupported CodeDirectory hash", error);

    hashes2.push_back(der::sequence({der::oid(oid),
                                     der::octetString(entry.hash)}));
  }

  const util::Bytes sha256 =
      der::sequence({der::oid(OIDSHA256), der::null()});
  const util::Bytes signedAttributes = der::setOf({
      attribute(OIDContentType, der::oid(OIDData)),
      attribute(OIDSigningTime, der::time(signingTime)),
      attribute(OIDMessageDigest,
                der::octetString(crypto::hash(crypto::SHA256, content))),
      attribute(OIDCDHashes, der::octetString(makeCDHashesPlist(hashes))),
      attribute(OIDCDHashes2, hashes2),
  });

  util::Bytes signature;

  if (!signDigest(identity.key, crypto::hash(crypto::SHA256,
                                             signedAttributes),
                  signature, error))
    return false;

  // The signed attributes are [0] IMPLICIT in the SignerInfo; the
  // signature covers them with the tag of a SET.
  util::Bytes implicitAttributes = signedAttributes;
  implicitAttributes[0] = der::contextTag(0, /*constructed=*/true);

  const util::Bytes signatureAlgorithm =
      identity.key.type == x509::RSA_KEY
          ? der::sequence({der::oid(OIDRSAWithSHA256), der::null()})
          : der::sequence({der::oid(OIDECDSAWithSHA256)});
  const util::Bytes signerInfo = der::sequence({
      der::integer(1),
      der::sequence({util::Bytes(leaf.issuer),
                     der::encode(der::TagInteger, leaf.serial)}),
      sha256,
      implicitAttributes,
      signatureAlgorithm,
      der::octetString(signature),
  });

  // The layout of Apple's codesign: the certificates as a SET OF in DER
  // order and indefinite lengths for ContentInfo, its [0], SignedData and
  // the empty encapsulated content.
  std::vector<util::Bytes> chain;

  for (const x509::Certificate &certificate : identity.chain)
    chain.push_back(certificate.der);

  util::Bytes certificates = der::setOf(chain);
  certificates[0] = der::contextTag(0, /*constructed=*/true);

  util::Bytes signedData = der::integer(1);
  util::append(signedData, der::encode(der::TagSet, sha256));
  util::append(signedData, indefinite(der::TagSequence, der::oid(OIDData)));
  util::append(signedData, certificates);
  util::append(signedData, der::encode(der::TagSet, signerInfo));

  util::Bytes contentInfo = der::oid(OIDSignedData);
  util::append(contentInfo,
               indefinite(der::contextTag(0, true),
                          indefinite(der::TagSequence, signedData)));
  der = indefinite(der::TagSequence, contentInfo);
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

  if (!parseSignedData(der, result, signer, error))
    return false;

  crypto::HashAlgorithm digestAlgorithm = crypto::UNKNOWN_HASH_ALGORITHM;

  if (signer.digestAlgorithm == OIDSHA256)
    digestAlgorithm = crypto::SHA256;
  else if (signer.digestAlgorithm == OIDSHA1)
    digestAlgorithm = crypto::SHA1;
  else if (signer.digestAlgorithm == OIDSHA384)
    digestAlgorithm = crypto::SHA384;
  else
    return fail("unsupported digest algorithm in the CMS signature", error);

  if (signer.messageDigest != crypto::hash(digestAlgorithm, content))
    return fail("the CMS signature does not match the CodeDirectory", error);

  util::Bytes attributes = signer.signedAttributes;
  attributes[0] = der::TagSet;
  const util::Bytes digest = crypto::hash(digestAlgorithm, attributes);
  const x509::Certificate &leaf = result.chain.front();
  const crypto::Backend &backend = crypto::getBackend();
  bool valid = false;

  if (leaf.keyType == x509::RSA_KEY) {
    valid = backend.verifyRSA(leaf.rsaKey, digestAlgorithm, digest.data(),
                              digest.size(), signer.signature, error);
  } else if (leaf.keyType == x509::EC_KEY) {
    der::Reader reader(signer.signature);
    der::Element sequence, r, s;
    util::Bytes rBytes, sBytes;

    if (reader.read(der::TagSequence, sequence)) {
      der::Reader values(sequence);

      if (values.read(der::TagInteger, r) &&
          values.read(der::TagInteger, s) && der::parseUnsigned(r, rBytes) &&
          der::parseUnsigned(s, sBytes) && rBytes.size() <= 32 &&
          sBytes.size() <= 32) {
        util::Bytes raw(32 - rBytes.size(), 0);
        util::append(raw, rBytes);
        raw.insert(raw.end(), 32 - sBytes.size(), 0);
        util::append(raw, sBytes);
        valid = backend.verifyECDSA(leaf.ecKey, digestAlgorithm,
                                    digest.data(), digest.size(), raw, error);
      }
    }
  }

  if (!valid)
    return fail("the CMS signature is not valid", error);

  for (size_t i = 0; i + 1 < result.chain.size(); ++i) {
    if (!x509::isSignedBy(result.chain[i], result.chain[i + 1], error))
      return fail("certificate " + std::to_string(i) +
                      " of the chain is not signed by its issuer",
                  error);
  }

  data = result;
  return true;
}

} // namespace cms
