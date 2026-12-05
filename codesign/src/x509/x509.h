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

#ifndef OSXCROSS_CODESIGN_X509_X509_H
#define OSXCROSS_CODESIGN_X509_X509_H

// X.509 certificates (RFC 5280), private keys in PEM (RFC 7468): PKCS#1
// (RFC 8017, A.1.2), PKCS#8 (RFC 5958) and SEC 1 (RFC 5915), and the
// identities of a "keychain" file: a PEM file or a PKCS#12 file.

#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "crypto/crypto.h"
#include "util/bytes.h"

namespace x509 {

enum KeyType { RSA_KEY, EC_KEY, UNKNOWN_KEY_TYPE };

struct Certificate {
  Certificate() : notBefore(0), notAfter(0), keyType(UNKNOWN_KEY_TYPE) {}

  util::Bytes der;
  util::Bytes tbs;         // the signed part, for checking the signature
  util::Bytes serial;      // the encoded INTEGER content
  util::Bytes issuer;      // the encoded Name
  util::Bytes subjectName; // the encoded Name
  // The attributes of the subject by short name ("CN", "OU", "O", "C",
  // "ST", "L", "emailAddress", "UID") or by OID.
  std::map<std::string, std::string> subject;
  std::string commonName;  // subject CN, for the "Authority=" lines
  int64_t notBefore;
  int64_t notAfter;
  KeyType keyType;
  crypto::RSAPublicKey rsaKey;
  crypto::ECPublicKey ecKey;
  std::set<std::string> extensions; // OIDs
  std::set<std::string> policies;   // certificatePolicies OIDs
  std::string signatureAlgorithm;   // OID
  util::Bytes signature;
};

bool parseCertificate(const util::Bytes &der, Certificate &certificate,
                      std::string &error);

// True if 'issuer' signed 'certificate' (RSA PKCS#1 v1.5 or ECDSA with
// SHA-1, SHA-256 or SHA-384).
bool isSignedBy(const Certificate &certificate, const Certificate &issuer,
                std::string &error);

struct PrivateKey {
  PrivateKey() : type(UNKNOWN_KEY_TYPE) {}

  KeyType type;
  crypto::RSAPrivateKey rsa;
  crypto::ECPrivateKey ec;
};

// A PKCS#8 PrivateKeyInfo, a PKCS#1 RSAPrivateKey or a SEC 1
// ECPrivateKey, all in DER.
bool parsePrivateKey(const util::Bytes &der, PrivateKey &key,
                     std::string &error);

// True if the private key belongs to the public key of the certificate.
bool matches(const PrivateKey &key, const Certificate &certificate);

// The blocks of a PEM file: (label, DER) in the order of the file.
bool parsePEM(const std::string &text,
              std::vector<std::pair<std::string, util::Bytes>> &blocks,
              std::string &error);

// A certificate with its private key and the chain to its root as far as
// the file has it: the signer first.
struct Identity {
  PrivateKey key;
  std::vector<Certificate> chain;
};

// The identities in a PEM file (private keys and certificates in any
// order) or a PKCS#12 file (with 'password'; needs the OpenSSL backend).
bool readIdentities(const util::Bytes &file, const std::string &password,
                    std::vector<Identity> &identities, std::string &error);

// The hexadecimal SHA-1 of the certificate, as Apple's tools name
// identities.
std::string getFingerprint(const Certificate &certificate);

} // namespace x509

#endif // OSXCROSS_CODESIGN_X509_X509_H
