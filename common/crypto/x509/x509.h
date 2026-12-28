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

#ifndef OSXCROSS_COMMON_CRYPTO_X509_X509_H
#define OSXCROSS_COMMON_CRYPTO_X509_X509_H

// X.509 certificates (RFC 5280), private keys in PEM (RFC 7468): PKCS#1
// (RFC 8017, A.1.2), PKCS#8 (RFC 5958) and SEC 1 (RFC 5915), and the
// identities of "keychain" files: PEM, PKCS#12 or DER certificates.

#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "common/base/util/bytes.h"
#include "common/crypto/crypto.h"
#include "common/crypto/x509/pkcs12.h"

namespace x509 {

enum KeyType { RSA_KEY, EC_KEY, UNKNOWN_KEY_TYPE };

// Bits of the keyUsage extension (RFC 5280, 4.2.1.3).
const uint16_t KeyUsageDigitalSignature = 1 << 0;
const uint16_t KeyUsageContentCommitment = 1 << 1; // nonRepudiation
const uint16_t KeyUsageKeyCertSign = 1 << 5;

struct Certificate {
  Certificate()
      : notBefore(0), notAfter(0), keyType(UNKNOWN_KEY_TYPE),
        hasBasicConstraints(false), isCA(false), pathLength(-1),
        hasKeyUsage(false), keyUsage(0), hasDuplicateExtension(false) {}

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
  // The extensions whose value is a UTF8String, by their OIDs.
  std::map<std::string, std::string> extensionTexts;
  std::set<std::string> policies;   // certificatePolicies OIDs
  std::set<std::string> extendedKeyUsages; // OIDs
  std::set<std::string> criticalExtensions; // OIDs
  // basicConstraints: cA, and pathLenConstraint or -1 without one.
  bool hasBasicConstraints;
  bool isCA;
  int pathLength;
  // keyUsage: bit n of the BIT STRING as 1 << n (KeyUsage* above).
  bool hasKeyUsage;
  uint16_t keyUsage;
  bool hasDuplicateExtension;
  // The content of the subjectKeyIdentifier extension; empty without one.
  util::Bytes subjectKeyIdentifier;
  // The keyIdentifier of the authorityKeyIdentifier extension; empty
  // without one.
  util::Bytes authorityKeyIdentifier;
  std::string signatureAlgorithm;   // OID
  util::Bytes signature;
};

// The common name in an encoded Name, such as Certificate::issuer; empty
// without one.
std::string getCommonName(const util::Bytes &name);

// A public key of another kind than RSA, P-256 and P-384 gives
// UNKNOWN_KEY_TYPE, also one with explicit curve parameters.
bool parseCertificate(const util::Bytes &der, Certificate &certificate,
                      std::string &error);

// Converts a DER ECDSA-Sig-Value to r || s for verifyECDSA. Rejects
// trailing bytes and integers that do not fit the curve's field size.
// The backend checks that both integers are in range.
bool decodeECDSASignature(const util::Bytes &der, crypto::Curve curve,
                          util::Bytes &signature);

// True if 'issuer' signed 'certificate' (RSA PKCS#1 v1.5 or ECDSA with
// SHA-1, SHA-256 or SHA-384).
bool isSignedBy(const Certificate &certificate, const Certificate &issuer,
                std::string &error);

// The last of 'candidates' with the name of the issuer of 'certificate',
// those that signed it first: a CA that was renewed with another key has
// several certificates of one name. At most 16 signatures are checked,
// beginning with the last candidate. Null if there is none.
const Certificate *findIssuer(const Certificate &certificate,
                              const std::vector<Certificate> &candidates);

struct PrivateKey {
  PrivateKey() : type(UNKNOWN_KEY_TYPE) {}

  KeyType type;
  crypto::RSAPrivateKey rsa;
  crypto::ECPrivateKey ec;
};

// A PKCS#8 PrivateKeyInfo, a PKCS#1 RSAPrivateKey or a SEC 1
// ECPrivateKey, all in DER. An EC key must be one of P-256 or P-384, with the
// OID of the curve, or one of P-256 with explicit parameters that all equal
// those of P-256.
bool parsePrivateKey(const util::Bytes &der, PrivateKey &key,
                     std::string &error);

// True if the private key belongs to the public key of the certificate.
bool matches(const PrivateKey &key, const Certificate &certificate);

// The blocks of a PEM file: (label, DER) in the order of the file. Encrypted
// blocks are returned as they are, still encrypted.
bool parsePEM(const std::string &text,
              std::vector<std::pair<std::string, util::Bytes>> &blocks,
              std::string &error);

// The certificates of a PEM file, also of one whose keys are encrypted.
std::vector<Certificate> readPEMCertificates(const util::Bytes &file);

// The private keys and certificates of one or more files.
struct KeyFile {
  std::vector<PrivateKey> keys;
  std::vector<Certificate> certificates;
  // The message of parsePrivateKey() about a key of the file that is of a
  // type without support, such as Ed25519. Such keys are not in 'keys'.
  std::string unsupportedKey;
};

// Adds the keys and certificates of a PEM file (private keys and
// certificates in any order), a certificate in DER, or a PKCS#12 file with
// 'password' to 'contents'. 'password' also decrypts the encrypted keys of a
// PEM file. Returns PKCS12_WRONG_PASSWORD only for PKCS#12 files and PEM files
// with encrypted keys, PKCS12_INVALID for every file that cannot be read.
PKCS12Status readKeyFile(const util::Bytes &file, const std::string &password,
                         KeyFile &contents, std::string &error);

// A certificate with its private key and the chain to its root as far as
// the certificates have it: the signer first.
struct Identity {
  PrivateKey key;
  std::vector<Certificate> chain;
};

// The identities of the keys: each key with every certificate of its
// public key, in the order of the keys and then of the certificates.
// Certificates that appear twice give one identity.
std::vector<Identity> buildIdentities(const KeyFile &contents);

// The hexadecimal SHA-1 of the certificate, as Apple's tools name
// identities.
std::string getFingerprint(const Certificate &certificate);

} // namespace x509

#endif // OSXCROSS_COMMON_CRYPTO_X509_X509_H
