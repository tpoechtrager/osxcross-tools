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

#ifndef OSXCROSS_COMMON_CRYPTO_CMS_CMS_H
#define OSXCROSS_COMMON_CRYPTO_CMS_CMS_H

// The CMS signature of a code signature (RFC 5652): SignedData over the
// first CodeDirectory as detached content, with the signer's certificate
// chain and the signed attributes that Apple's codesign writes: content
// type, signing time, message digest, and the CDHashes of all
// CodeDirectories as a property list (1.2.840.113635.100.9.1) and as
// (algorithm, hash) pairs (1.2.840.113635.100.9.2). A time-stamp token
// (RFC 3161) of the signature value can follow as an unsigned attribute.

#include <cstdint>
#include <functional>
#include <string>
#include <utility>
#include <vector>

#include "common/base/util/bytes.h"
#include "common/crypto/crypto.h"
#include "common/crypto/x509/x509.h"

namespace cms {

struct CodeDirectoryHash {
  uint8_t hashType;  // of the CodeDirectory
  util::Bytes hash;  // its full hash with that type
};

// Gets a TimeStampToken (RFC 3161) for 'signature', the signature value
// of the signer. A false return fails the signing with 'error'.
typedef std::function<bool(const util::Bytes &signature, util::Bytes &token,
                           std::string &error)>
    Timestamper;

// SignedData with SHA-256 as the digest. 'content' is the first
// CodeDirectory; 'hashes' has an entry for each CodeDirectory, the first
// one first. 'signingTime' is in seconds since 1970. With 'timestamper',
// the token goes into the unsigned attributes of the signer.
bool sign(const x509::Identity &identity, const util::Bytes &content,
          const std::vector<CodeDirectoryHash> &hashes, int64_t signingTime,
          util::Bytes &der, std::string &error,
          const Timestamper &timestamper = Timestamper());

// The detached SignedData that Apple's productsign puts into the
// x-signature of a package (XAR): SHA-1 as the digest, the signed
// attributes content type, signing time and message digest, the signer by
// issuer and serial number, rsaEncryption with SHA-1, and the layout of
// sign() (indefinite lengths for the outer elements, the certificates of
// the chain in DER order). 'content' is the detached content: the SHA-1 of
// the compressed table of contents (the checksum of the archive); the
// message digest is the SHA-1 of it. Only RSA keys; 'timestamper' gets the
// signature value as for sign().
bool signPackage(const x509::Identity &identity, const util::Bytes &content,
                 int64_t signingTime, util::Bytes &der, std::string &error,
                 const Timestamper &timestamper = Timestamper());

struct SignedData {
  SignedData()
      : signingTime(0), hasSigningTime(false), timestamp(0),
        hasCDHashes(false), hasCDHashes2(false), detached(true),
        hasSignedAttributes(false), strict(false),
        digestAlgorithm(crypto::UNKNOWN_HASH_ALGORITHM) {}

  std::vector<x509::Certificate> certificates; // in the order of the CMS
  std::vector<x509::Certificate> chain; // the signer and its issuers
  int64_t signingTime;                  // 0 if there is none
  bool hasSigningTime; // tells a time of 0 from none
  // The time of the time-stamp token in the unsigned attributes of the
  // signer, 0 if there is none. Only verify() checks the token.
  int64_t timestamp;
  // The authority of the time-stamp token and the issuers in the token, as
  // far as it has them; only verify() sets it. The token's signature and
  // this chain are checked, not that it ends at a trusted root.
  std::vector<x509::Certificate> timestampChain;
  // The CDHashes of the two signed attributes that have them, if they are
  // there: truncated to 20 bytes in the property list, and complete with
  // the OID of the algorithm. checkCDHashes() compares them.
  bool hasCDHashes;
  std::vector<util::Bytes> cdHashes;
  bool hasCDHashes2;
  std::vector<std::pair<std::string, util::Bytes>> cdHashes2;
  bool detached; // without encapsulated content, which verify() ignores
  // Without signed attributes, the signature covers the content itself.
  bool hasSignedAttributes;
  // The SignedData is detached id-data, and the signed attributes have this
  // content type and the message digest, each once and with one value
  // (RFC 5652, 11.1 and 11.2). verify() does not demand that.
  bool strict;
  // The digest algorithm and the signature value of the signer; only verify()
  // sets them.
  crypto::HashAlgorithm digestAlgorithm;
  util::Bytes signature;
};

// Reads SignedData without checking it, for codesign -d.
bool parse(const util::Bytes &der, SignedData &data, std::string &error);

// Checks the signature of the signer over the signed attributes and the
// message digest of 'content', or over 'content' without signed attributes,
// the signatures of the chain and a time-stamp token. Unsigned attributes
// other than a time-stamp token fail, as with Apple's codesign. Trust in the
// root is not checked; that is what requirements are for.
bool verify(const util::Bytes &der, const util::Bytes &content,
            SignedData &data, std::string &error);

// For a SignedData that contains what it signs, such as a provisioning
// profile: the content must be of the type id-data, there must be exactly one
// signer with its certificate, and signed attributes, if there are any, must
// have the content type and the message digest once each. Checks the signature
// of the signer over that content; unsigned attributes are not looked at.
// The chain is not checked: the caller has to verify data.chain.front() with
// data.certificates against its anchors. 'content' is set only on success.
bool verifyContent(const util::Bytes &der, SignedData &data,
                   util::Bytes &content, std::string &error);

// Whether each CDHashes attribute that is there names exactly the
// CodeDirectories 'hashes'. True if there is none; the signature then covers
// only the first CodeDirectory.
bool checkCDHashes(const SignedData &data,
                   std::vector<CodeDirectoryHash> hashes);

// The code signatures of Xcode 6 and 7: detached id-data, in most without
// signed attributes. Checks the first signer's signature over 'content'
// directly, or with signed attributes, as in Xcode 7.2.1 and 7.3, over
// these. They must then have the content type id-data and the message digest
// of 'content', each once and with one value; the CDHashes in them are not
// compared with anything. Rejects unsigned attributes and encapsulated data.
// Sets only the certificates and the chain in 'data'. The caller must
// validate the signer's certificate (data.chain.front()) and its chain.
bool verifyDirect(const util::Bytes &der, const util::Bytes &content,
                  SignedData &data, std::string &error);

// The result of checking a time-stamp token. Apple's codesign reports
// most of them with a message of their own when it signs.
enum TimestampStatus {
  TIMESTAMP_VALID,
  TIMESTAMP_MALFORMED,
  // The authority's signature over the TSTInfo does not match, or its
  // certificate is not in the token.
  TIMESTAMP_BAD_SIGNATURE,
  // The chain of the authority is not valid for time-stamping, such as
  // without the extended key usage timeStamping.
  TIMESTAMP_UNTRUSTED,
  TIMESTAMP_WRONG_NONCE,
  // The time is outside the validity of a certificate of the chain.
  TIMESTAMP_BAD_TIME,
  // The message imprint is neither SHA-1 nor SHA-256.
  TIMESTAMP_BAD_ALGORITHM,
  // The message imprint is not the hash of the signature.
  TIMESTAMP_WRONG_IMPRINT
};

// A TimeStampReq (RFC 3161, 2.4.1) as Apple's codesign sends it: the
// hash of 'signature' as the message imprint, the policy 1.2.3.4.5.6 (not
// with 'withPolicy' false), 'nonce' and a request for the authority's
// certificate. 'imprint' is SHA-1 or SHA-256.
util::Bytes makeTimestampRequest(
    const util::Bytes &signature, const util::Bytes &nonce,
    crypto::HashAlgorithm imprint = crypto::SHA256, bool withPolicy = true);

// The PKIStatus of a TimeStampResp (RFC 3161, 2.4.2) and its token, empty
// if there is none. False if the response cannot be read.
bool parseTimestampResponse(const util::Bytes &der, int64_t &status,
                            util::Bytes &token);

struct TimestampToken {
  TimestampToken() : time(0) {}

  int64_t time; // genTime in seconds since 1970, without fractions
  std::vector<x509::Certificate> chain; // the authority and its issuers
};

// Checks a TimeStampToken (RFC 3161, 2.4.2) for 'signature', the
// signature value of a signer, in the order of Apple's codesign: the
// authority's signature, its chain, the nonce, the time, the message
// imprint. 'nonce' is the one of the request as it was sent, with or without
// leading zeros (a DER integer, and so the token, has none); empty to leave it
// unchecked.
TimestampStatus verifyTimestampToken(const util::Bytes &token,
                                     const util::Bytes &signature,
                                     const util::Bytes &nonce,
                                     TimestampToken &result,
                                     std::string &error);

} // namespace cms

#endif // OSXCROSS_COMMON_CRYPTO_CMS_CMS_H
