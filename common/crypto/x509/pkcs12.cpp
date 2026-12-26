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

#include "common/crypto/x509/pkcs12.h"

#include "common/crypto/crypto.h"
#include "common/crypto/kdf.h"
#include "common/crypto/md5.h"
#include "common/crypto/der/der.h"

namespace x509 {

namespace {

const char *const OIDData = "1.2.840.113549.1.7.1";
const char *const OIDEncryptedData = "1.2.840.113549.1.7.6";
const char *const OIDKeyBag = "1.2.840.113549.1.12.10.1.1";
const char *const OIDShroudedKeyBag = "1.2.840.113549.1.12.10.1.2";
const char *const OIDCertBag = "1.2.840.113549.1.12.10.1.3";
const char *const OIDSafeContentsBag = "1.2.840.113549.1.12.10.1.6";
const char *const OIDX509Certificate = "1.2.840.113549.1.9.22.1";
const char *const OIDPBES2 = "1.2.840.113549.1.5.13";
const char *const OIDPBKDF2 = "1.2.840.113549.1.5.12";
const char *const OIDPBMAC1 = "1.2.840.113549.1.5.14";

// Iteration counts above this are taken for a broken or hostile file.
const int64_t MaxIterations = 10000000;

// Nested SafeContents bags deeper than this are rejected.
const int MaxNesting = 8;

struct HashName {
  const char *oid;
  crypto::HashAlgorithm algorithm;
};

// The digest algorithms of a MacData and the PRFs of PBKDF2 and PBMAC1.
const HashName Digests[] = {{"1.3.14.3.2.26", crypto::SHA1},
                            {"2.16.840.1.101.3.4.2.1", crypto::SHA256},
                            {"2.16.840.1.101.3.4.2.2", crypto::SHA384}};
const HashName HMACs[] = {{"1.2.840.113549.2.7", crypto::SHA1},
                          {"1.2.840.113549.2.9", crypto::SHA256},
                          {"1.2.840.113549.2.10", crypto::SHA384},
                          {"1.2.840.113549.2.11", crypto::SHA512}};

template <size_t count>
crypto::HashAlgorithm findHash(const HashName (&names)[count],
                               const std::string &oid) {
  for (const HashName &name : names) {
    if (oid == name.oid)
      return name.algorithm;
  }

  return crypto::UNKNOWN_HASH_ALGORITHM;
}

struct PBEScheme {
  const char *oid;
  crypto::BlockCipher cipher;
  size_t keySize; // as derived; 2-key triple DES is expanded to 24 bytes
};

// RFC 7292, appendix C.
const PBEScheme PKCS12Schemes[] = {
    {"1.2.840.113549.1.12.1.3", crypto::TRIPLE_DES, 24},
    {"1.2.840.113549.1.12.1.4", crypto::TRIPLE_DES, 16},
    {"1.2.840.113549.1.12.1.5", crypto::RC2, 16},
    {"1.2.840.113549.1.12.1.6", crypto::RC2, 5}};

// The encryption schemes of PBES2.
const PBEScheme PBES2Ciphers[] = {
    {"2.16.840.1.101.3.4.1.2", crypto::AES, 16},
    {"2.16.840.1.101.3.4.1.22", crypto::AES, 24},
    {"2.16.840.1.101.3.4.1.42", crypto::AES, 32},
    {"1.2.840.113549.3.7", crypto::TRIPLE_DES, 24}};

// The password in the encodings that the schemes need.
struct Password {
  util::Bytes utf8;
  // The BMPString with two zero bytes at the end, or empty for an empty
  // password in the encoding of RFC 7292, B.1.
  util::Bytes bmp;
};

// UTF-16 big-endian, as OpenSSL converts passwords. Text that is not
// UTF-8 is taken as Latin-1, as OpenSSL does.
util::Bytes toBMPString(const std::string &text) {
  util::Bytes result;
  bool valid = true;

  for (size_t i = 0; i < text.size() && valid;) {
    const unsigned char first = static_cast<unsigned char>(text[i]);
    const size_t length = first < 0x80             ? 1
                          : (first & 0xe0) == 0xc0 ? 2
                          : (first & 0xf0) == 0xe0 ? 3
                          : (first & 0xf8) == 0xf0 ? 4
                                                   : 0;
    unsigned code = length == 1   ? first
                    : length == 2 ? first & 0x1fu
                    : length == 3 ? first & 0x0fu
                                  : first & 0x07u;

    if (!length || i + length > text.size()) {
      valid = false;
      break;
    }

    for (size_t k = 1; k < length; ++k) {
      const unsigned char next = static_cast<unsigned char>(text[i + k]);
      valid = valid && (next & 0xc0) == 0x80;
      code = code << 6 | (next & 0x3fu);
    }

    if (code >= 0x10000) {
      code -= 0x10000;
      const unsigned high = 0xd800 + (code >> 10);
      const unsigned low = 0xdc00 + (code & 0x3ff);
      result.push_back(static_cast<uint8_t>(high >> 8));
      result.push_back(static_cast<uint8_t>(high));
      code = low;
    }

    result.push_back(static_cast<uint8_t>(code >> 8));
    result.push_back(static_cast<uint8_t>(code));
    i += length;
  }

  if (!valid) {
    result.clear();

    for (char c : text) {
      result.push_back(0);
      result.push_back(static_cast<uint8_t>(c));
    }
  }

  result.push_back(0);
  result.push_back(0);
  return result;
}

bool readAlgorithm(der::Reader &reader, std::string &oid,
                   der::Element &parameters) {
  der::Element algorithm, type;

  if (!reader.read(der::TagSequence, algorithm))
    return false;

  der::Reader algorithmReader(algorithm);
  parameters = der::Element();
  return algorithmReader.read(der::TagOID, type) &&
         der::parseOID(type, oid) &&
         (algorithmReader.atEnd() || algorithmReader.next(parameters));
}

bool readIterations(der::Reader &reader, uint32_t &iterations) {
  der::Element element;
  int64_t value = 0;

  if (!reader.read(der::TagInteger, element) ||
      !der::parseInteger(element, value) || value < 1 ||
      value > MaxIterations)
    return false;

  iterations = static_cast<uint32_t>(value);
  return true;
}

// PBKDF2-params (RFC 8018, A.2). 'keySize' is set from the parameters if
// they have a key length.
bool readPBKDF2(const der::Element &parameters, util::Bytes &salt,
                uint32_t &iterations, size_t &keySize,
                crypto::HashAlgorithm &prf) {
  der::Reader reader(parameters);
  der::Element saltElement, keyLength;
  bool hasKeyLength = false;
  int64_t length = 0;
  prf = crypto::SHA1;

  if (parameters.tag != der::TagSequence ||
      !reader.read(der::TagOctetString, saltElement) ||
      !readIterations(reader, iterations) ||
      !reader.readOptional(der::TagInteger, keyLength, hasKeyLength) ||
      (hasKeyLength &&
       (!der::parseInteger(keyLength, length) || length < 1 || length > 64)))
    return false;

  salt = saltElement.getContent();

  if (hasKeyLength)
    keySize = static_cast<size_t>(length);

  if (!reader.atEnd()) {
    std::string oid;
    der::Element ignored;

    if (!readAlgorithm(reader, oid, ignored))
      return false;

    prf = findHash(HMACs, oid);
  }

  return prf != crypto::UNKNOWN_HASH_ALGORITHM && reader.atEnd();
}

// Removes the padding of RFC 8018, 6.1.1 (the same as PKCS#7). Fails for
// a wrong key, which leaves random bytes.
bool removePadding(util::Bytes &data, size_t blockSize) {
  if (data.empty())
    return false;

  const size_t count = data.back();

  if (count < 1 || count > blockSize || count > data.size())
    return false;

  for (size_t i = data.size() - count; i < data.size(); ++i) {
    if (data[i] != count)
      return false;
  }

  data.resize(data.size() - count);
  return true;
}

class Reader {
public:
  Reader(const std::string &password,
         std::vector<util::Bytes> &privateKeys,
         std::vector<util::Bytes> &certificates)
      : backend(crypto::getBackend()), privateKeys(privateKeys),
        certificates(certificates), passwordCount(1), selected(0),
        hasMAC(false), iterationsLeft(MaxKeyIterations),
        what("the PKCS#12 file") {
    passwords[0].utf8 = util::toBytes(password);
    passwords[0].bmp = toBMPString(password);

    // An empty password is either no bytes (RFC 7292, B.1) or an empty
    // BMPString with its terminator, as OpenSSL writes it.
    if (password.empty()) {
      passwords[0].bmp.clear();
      passwords[1].bmp = util::Bytes(2);
      passwordCount = 2;
    }
  }

  PKCS12Status read(const util::Bytes &file, std::string &error);

  // Decrypts an EncryptedPrivateKeyInfo that is not in a PKCS#12 file.
  // 'budget' is what is left of the iterations of the file that has it.
  PKCS12Status readEncryptedKey(const util::Bytes &info, int64_t &budget,
                                util::Bytes &key, std::string &error);

private:
  PKCS12Status fail(PKCS12Status status, const std::string &message,
                    std::string &error) {
    error = message;
    return status;
  }

  // Takes the iterations of a derivation that is about to be made from
  // the budget of the file.
  bool spend(uint32_t iterations) {
    iterationsLeft -= iterations;
    return iterationsLeft >= 0;
  }

  std::string tooManyIterations() const {
    return std::string(what) +
           " needs too many iterations of its key derivations";
  }

  std::string cannotDecrypt() const {
    return std::string("cannot decrypt ") + what;
  }

  PKCS12Status decryptKeyInfo(const der::Element &value, util::Bytes &key,
                              std::string &error);

  PKCS12Status checkMAC(const der::Element &macData,
                        const util::Bytes &authSafe, std::string &error);
  bool computeMAC(const der::Element &algorithm,
                  const der::Element &parameters, const util::Bytes &salt,
                  uint32_t iterations, const Password &password,
                  const util::Bytes &authSafe, util::Bytes &mac);
  PKCS12Status decrypt(const std::string &oid,
                       const der::Element &parameters,
                       const util::Bytes &input, util::Bytes &output,
                       std::string &error);
  PKCS12Status decryptWith(const Password &password, const std::string &oid,
                           const der::Element &parameters,
                           const util::Bytes &input, util::Bytes &output,
                           std::string &error);
  PKCS12Status readSafeContents(const util::Bytes &data, bool decrypted,
                                int depth, std::string &error);
  PKCS12Status readBag(const der::Element &bag, int depth,
                       std::string &error);

  const crypto::Backend &backend;
  std::vector<util::Bytes> &privateKeys;
  std::vector<util::Bytes> &certificates;
  Password passwords[2];
  int passwordCount;
  // The password that the MAC confirmed, or 0 without MAC.
  int selected;
  bool hasMAC;
  int64_t iterationsLeft;
  const char *what; // names the input in messages
};

PKCS12Status Reader::read(const util::Bytes &file, std::string &error) {
  // BER from other programs: indefinite lengths become definite ones.
  util::Bytes data;

  if (!der::convertBER(file, data))
    return fail(PKCS12_INVALID, "not a PKCS#12 file", error);

  der::Reader top(data);
  der::Element pfx, version, authSafe, macData;
  int64_t versionNumber = 0;

  if (!top.read(der::TagSequence, pfx) || !top.atEnd())
    return fail(PKCS12_INVALID, "not a PKCS#12 file", error);

  der::Reader pfxReader(pfx);
  bool present = false;

  if (!pfxReader.read(der::TagInteger, version) ||
      !der::parseInteger(version, versionNumber) || versionNumber != 3 ||
      !pfxReader.read(der::TagSequence, authSafe) ||
      !pfxReader.readOptional(der::TagSequence, macData, present) ||
      !pfxReader.atEnd())
    return fail(PKCS12_INVALID, "not a PKCS#12 file", error);

  der::Reader contentInfo(authSafe);
  der::Element type, wrapper, octets;
  std::string oid;
  util::Bytes content;

  if (!contentInfo.read(der::TagOID, type) || !der::parseOID(type, oid))
    return fail(PKCS12_INVALID, "not a PKCS#12 file", error);

  if (oid != OIDData)
    return fail(PKCS12_INVALID,
                "PKCS#12 files protected with public keys are not supported",
                error);

  if (!contentInfo.read(der::contextTag(0, /*constructed=*/true), wrapper))
    return fail(PKCS12_INVALID, "not a PKCS#12 file", error);

  der::Reader wrapperReader(wrapper);

  if (!wrapperReader.next(octets) ||
      !der::readOctets(octets, der::TagOctetString, content))
    return fail(PKCS12_INVALID, "not a PKCS#12 file", error);

  if (present) {
    hasMAC = true;
    const PKCS12Status status = checkMAC(macData, content, error);

    if (status != PKCS12_OK)
      return status;
  }

  der::Reader safeReader(content);
  der::Element safe;

  if (!safeReader.read(der::TagSequence, safe) || !safeReader.atEnd())
    return fail(PKCS12_INVALID, "invalid PKCS#12 contents", error);

  der::Reader infos(safe);

  while (!infos.atEnd()) {
    der::Element info, infoType, explicitContent, inner;

    if (!infos.read(der::TagSequence, info))
      return fail(PKCS12_INVALID, "invalid PKCS#12 contents", error);

    der::Reader infoReader(info);

    if (!infoReader.read(der::TagOID, infoType) ||
        !der::parseOID(infoType, oid) ||
        !infoReader.read(der::contextTag(0, /*constructed=*/true),
                         explicitContent))
      return fail(PKCS12_INVALID, "invalid PKCS#12 contents", error);

    der::Reader explicitReader(explicitContent);

    if (!explicitReader.next(inner))
      return fail(PKCS12_INVALID, "invalid PKCS#12 contents", error);

    util::Bytes safeContents;

    if (oid == OIDData) {
      if (!der::readOctets(inner, der::TagOctetString, safeContents))
        return fail(PKCS12_INVALID, "invalid PKCS#12 contents", error);
    } else if (oid == OIDEncryptedData) {
      // EncryptedData (RFC 5652, 8) with an EncryptedContentInfo.
      der::Reader encryptedData(inner);
      der::Element dataVersion, encryptedInfo, contentType, encrypted;
      std::string algorithm;
      der::Element parameters;
      util::Bytes input;

      if (inner.tag != der::TagSequence ||
          !encryptedData.read(der::TagInteger, dataVersion) ||
          !encryptedData.read(der::TagSequence, encryptedInfo))
        return fail(PKCS12_INVALID, "invalid PKCS#12 contents", error);

      der::Reader infoFields(encryptedInfo);

      if (!infoFields.read(der::TagOID, contentType) ||
          !readAlgorithm(infoFields, algorithm, parameters) ||
          !infoFields.next(encrypted) ||
          !der::readOctets(encrypted, der::contextTag(0, /*constructed=*/false),
                      input))
        return fail(PKCS12_INVALID, "invalid PKCS#12 contents", error);

      const PKCS12Status status =
          decrypt(algorithm, parameters, input, safeContents, error);

      if (status != PKCS12_OK)
        return status;
    } else {
      return fail(PKCS12_INVALID,
                  "PKCS#12 contents of type " + oid + " are not supported",
                  error);
    }

    const PKCS12Status status = readSafeContents(
        safeContents, oid == OIDEncryptedData, 0, error);

    if (status != PKCS12_OK)
      return status;
  }

  return PKCS12_OK;
}

PKCS12Status Reader::checkMAC(const der::Element &macData,
                              const util::Bytes &authSafe,
                              std::string &error) {
  // MacData (RFC 7292, 4): a DigestInfo, the salt and the iterations.
  der::Reader reader(macData);
  der::Element digestInfo, digest, saltElement;
  uint32_t iterations = 1;

  if (!reader.read(der::TagSequence, digestInfo) ||
      !reader.read(der::TagOctetString, saltElement) ||
      (!reader.atEnd() && !readIterations(reader, iterations)))
    return fail(PKCS12_INVALID, "invalid MAC in the PKCS#12 file", error);

  der::Reader digestReader(digestInfo);
  der::Element algorithm, type, parameters;

  if (!digestReader.read(der::TagSequence, algorithm) ||
      !digestReader.read(der::TagOctetString, digest))
    return fail(PKCS12_INVALID, "invalid MAC in the PKCS#12 file", error);

  der::Reader algorithmReader(algorithm);

  if (!algorithmReader.read(der::TagOID, type) ||
      (!algorithmReader.atEnd() && !algorithmReader.next(parameters)))
    return fail(PKCS12_INVALID, "invalid MAC in the PKCS#12 file", error);

  bool supported = false;

  for (int i = 0; i < passwordCount; ++i) {
    util::Bytes mac;

    if (!computeMAC(type, parameters, saltElement.getContent(), iterations,
                    passwords[i], authSafe, mac)) {
      if (iterationsLeft < 0)
        return fail(PKCS12_INVALID, tooManyIterations(), error);

      continue;
    }

    supported = true;

    if (mac == digest.getContent()) {
      selected = i;
      return PKCS12_OK;
    }
  }

  if (!supported)
    return fail(PKCS12_INVALID,
                "the MAC algorithm of the PKCS#12 file is not supported",
                error);

  return fail(PKCS12_WRONG_PASSWORD,
              "the MAC of the PKCS#12 file does not match (wrong password?)",
              error);
}

bool Reader::computeMAC(const der::Element &algorithm,
                        const der::Element &parameters,
                        const util::Bytes &salt, uint32_t iterations,
                        const Password &password,
                        const util::Bytes &authSafe, util::Bytes &mac) {
  std::string oid;

  if (!der::parseOID(algorithm, oid))
    return false;

  const crypto::HashAlgorithm hash = findHash(Digests, oid);

  if (hash != crypto::UNKNOWN_HASH_ALGORITHM) {
    // RFC 7292, B.4: the key comes from the PKCS#12 key derivation.
    if (!spend(iterations))
      return false;

    const util::Bytes key = crypto::derivePKCS12Key(
        backend, hash, password.bmp, salt, iterations, 3,
        crypto::getDigestSize(hash));
    mac = crypto::hmac(backend, hash, key, authSafe);
    return true;
  }

  if (oid != OIDPBMAC1 || parameters.tag != der::TagSequence)
    return false;

  // PBMAC1-params (RFC 9579, 3.2): PBKDF2 and the HMAC to use. The salt
  // and iterations of the MacData are ignored.
  der::Reader reader(parameters);
  std::string kdf, scheme;
  der::Element kdfParameters, schemeParameters;
  util::Bytes pbkdf2Salt;
  uint32_t pbkdf2Iterations = 0;
  size_t keySize = 0;
  crypto::HashAlgorithm prf = crypto::UNKNOWN_HASH_ALGORITHM;

  if (!readAlgorithm(reader, kdf, kdfParameters) ||
      !readAlgorithm(reader, scheme, schemeParameters) || kdf != OIDPBKDF2 ||
      !readPBKDF2(kdfParameters, pbkdf2Salt, pbkdf2Iterations, keySize, prf))
    return false;

  const crypto::HashAlgorithm macHash = findHash(HMACs, scheme);

  if (macHash == crypto::UNKNOWN_HASH_ALGORITHM || !keySize ||
      !spend(pbkdf2Iterations))
    return false;

  const util::Bytes key = crypto::pbkdf2(backend, prf, password.utf8,
                                         pbkdf2Salt, pbkdf2Iterations,
                                         keySize);
  mac = crypto::hmac(backend, macHash, key, authSafe);
  return true;
}

PKCS12Status Reader::decrypt(const std::string &oid,
                             const der::Element &parameters,
                             const util::Bytes &input, util::Bytes &output,
                             std::string &error) {
  // OpenSSL encodes an empty password in its MAC and its encryption
  // differently, so each encoding is tried, the one of the MAC first.
  std::string firstError;
  PKCS12Status firstStatus = PKCS12_INVALID;

  for (int i = 0; i < passwordCount; ++i) {
    const int index = (selected + i) % passwordCount;
    std::string attemptError;
    PKCS12Status status = decryptWith(passwords[index], oid, parameters,
                                      input, output, attemptError);

    // Both kinds of encrypted data are a DER SEQUENCE. With the wrong
    // encoding, the padding is right by chance once in about 256 tries.
    der::Reader reader(output);
    der::Element sequence;

    if (status == PKCS12_OK &&
        (!reader.read(der::TagSequence, sequence) || !reader.atEnd())) {
      status = PKCS12_WRONG_PASSWORD;
      attemptError = cannotDecrypt() + " (wrong password?)";
    }

    if (status == PKCS12_OK)
      return status;

    if (i == 0) {
      firstStatus = status;
      firstError = attemptError;
    }

    if (status != PKCS12_WRONG_PASSWORD)
      break;
  }

  error = firstError;
  return firstStatus;
}

PKCS12Status Reader::decryptWith(const Password &password,
                                 const std::string &oid,
                                 const der::Element &parameters,
                                 const util::Bytes &input,
                                 util::Bytes &output, std::string &error) {
  crypto::BlockCipher cipher = crypto::UNKNOWN_BLOCK_CIPHER;
  util::Bytes key, iv;
  der::Reader reader(parameters);

  for (const PBEScheme &scheme : PKCS12Schemes) {
    if (oid != scheme.oid)
      continue;

    // pkcs-12PbeParams (RFC 7292, C): the salt and the iterations; keys
    // and IVs come from the PKCS#12 key derivation with SHA-1.
    der::Element salt;
    uint32_t iterations = 0;

    if (parameters.tag != der::TagSequence ||
        !reader.read(der::TagOctetString, salt) ||
        !readIterations(reader, iterations))
      return fail(PKCS12_INVALID, "invalid encryption parameters", error);

    if (!spend(iterations))
      return fail(PKCS12_INVALID, tooManyIterations(), error);

    cipher = scheme.cipher;
    key = crypto::derivePKCS12Key(backend, crypto::SHA1, password.bmp,
                                  salt.getContent(), iterations, 1,
                                  scheme.keySize);
    iv = crypto::derivePKCS12Key(backend, crypto::SHA1, password.bmp,
                                 salt.getContent(), iterations, 2,
                                 crypto::getBlockSize(cipher));

    // Two-key triple DES uses the first key again as the third.
    if (cipher == crypto::TRIPLE_DES && key.size() == 16)
      key.insert(key.end(), key.begin(), key.begin() + 8);
  }

  if (oid == OIDPBES2) {
    // PBES2-params (RFC 8018, A.4): PBKDF2 and the encryption scheme.
    std::string kdf, scheme;
    der::Element kdfParameters, schemeParameters;
    util::Bytes salt;
    uint32_t iterations = 0;
    size_t keySize = 0;
    crypto::HashAlgorithm prf = crypto::UNKNOWN_HASH_ALGORITHM;

    if (parameters.tag != der::TagSequence ||
        !readAlgorithm(reader, kdf, kdfParameters) ||
        !readAlgorithm(reader, scheme, schemeParameters))
      return fail(PKCS12_INVALID, "invalid encryption parameters", error);

    for (const PBEScheme &entry : PBES2Ciphers) {
      if (scheme == entry.oid) {
        cipher = entry.cipher;
        keySize = entry.keySize;
      }
    }

    if (kdf != OIDPBKDF2 || cipher == crypto::UNKNOWN_BLOCK_CIPHER)
      return fail(PKCS12_INVALID,
                  "the encryption scheme " + kdf + " with " + scheme +
                      " is not supported",
                  error);

    const size_t schemeKeySize = keySize;

    if (!readPBKDF2(kdfParameters, salt, iterations, keySize, prf) ||
        keySize != schemeKeySize || schemeParameters.tag != der::TagOctetString)
      return fail(PKCS12_INVALID, "invalid encryption parameters", error);

    if (!spend(iterations))
      return fail(PKCS12_INVALID, tooManyIterations(), error);

    iv = schemeParameters.getContent();
    key = crypto::pbkdf2(backend, prf, password.utf8, salt, iterations,
                         keySize);
  }

  if (cipher == crypto::UNKNOWN_BLOCK_CIPHER)
    return fail(PKCS12_INVALID,
                "the encryption scheme " + oid + " is not supported", error);

  std::string reason;

  if (!backend.decryptCBC(cipher, key, iv, input, output, reason))
    return fail(PKCS12_INVALID, cannotDecrypt() + ": " + reason, error);

  if (!removePadding(output, crypto::getBlockSize(cipher)))
    return fail(PKCS12_WRONG_PASSWORD,
                cannotDecrypt() + " (wrong password?)", error);

  return PKCS12_OK;
}

PKCS12Status Reader::readSafeContents(const util::Bytes &data,
                                      bool decrypted, int depth,
                                      std::string &error) {
  der::Reader reader(data);
  der::Element bags;

  // Without a MAC, a wrong password can show only here: the padding of
  // the decrypted data can be right by chance.
  if (!reader.read(der::TagSequence, bags) || !reader.atEnd())
    return decrypted && !hasMAC
               ? fail(PKCS12_WRONG_PASSWORD,
                      "cannot decrypt the PKCS#12 file (wrong password?)",
                      error)
               : fail(PKCS12_INVALID, "invalid PKCS#12 contents", error);

  der::Reader bagReader(bags);

  while (!bagReader.atEnd()) {
    der::Element bag;

    if (!bagReader.read(der::TagSequence, bag))
      return fail(PKCS12_INVALID, "invalid PKCS#12 contents", error);

    const PKCS12Status status = readBag(bag, depth, error);

    if (status != PKCS12_OK)
      return status;
  }

  return PKCS12_OK;
}

PKCS12Status Reader::readBag(const der::Element &bag, int depth,
                             std::string &error) {
  // SafeBag (RFC 7292, 4.2): the type, the value and attributes, which
  // are not needed: keys and certificates are matched by their public
  // keys.
  der::Reader reader(bag);
  der::Element type, wrapper, value;
  std::string oid;

  if (!reader.read(der::TagOID, type) || !der::parseOID(type, oid) ||
      !reader.read(der::contextTag(0, /*constructed=*/true), wrapper))
    return fail(PKCS12_INVALID, "invalid PKCS#12 contents", error);

  der::Reader wrapperReader(wrapper);

  if (!wrapperReader.next(value))
    return fail(PKCS12_INVALID, "invalid PKCS#12 contents", error);

  if (oid == OIDKeyBag) {
    privateKeys.push_back(value.getEncoding());
  } else if (oid == OIDShroudedKeyBag) {
    util::Bytes key;
    const PKCS12Status status = decryptKeyInfo(value, key, error);

    if (status != PKCS12_OK)
      return status;

    privateKeys.push_back(key);
  } else if (oid == OIDCertBag) {
    // CertBag (RFC 7292, 4.2.3); other types than X.509 are skipped.
    der::Reader certReader(value);
    der::Element certType, certWrapper, certValue;
    std::string certOID;
    util::Bytes certificate;

    if (value.tag != der::TagSequence ||
        !certReader.read(der::TagOID, certType) ||
        !der::parseOID(certType, certOID) ||
        !certReader.read(der::contextTag(0, /*constructed=*/true),
                         certWrapper))
      return fail(PKCS12_INVALID, "invalid PKCS#12 contents", error);

    der::Reader certValueReader(certWrapper);

    if (certOID == OIDX509Certificate) {
      if (!certValueReader.next(certValue) ||
          !der::readOctets(certValue, der::TagOctetString, certificate))
        return fail(PKCS12_INVALID, "invalid PKCS#12 contents", error);

      certificates.push_back(certificate);
    }
  } else if (oid == OIDSafeContentsBag) {
    if (depth >= MaxNesting)
      return fail(PKCS12_INVALID, "PKCS#12 bags are nested too deeply",
                  error);

    const PKCS12Status status = readSafeContents(
        value.getEncoding(), /*decrypted=*/false, depth + 1, error);

    if (status != PKCS12_OK)
      return status;
  }

  return PKCS12_OK;
}

// EncryptedPrivateKeyInfo (RFC 5958, 3).
PKCS12Status Reader::decryptKeyInfo(const der::Element &value,
                                    util::Bytes &key, std::string &error) {
  der::Reader keyReader(value);
  std::string algorithm;
  der::Element parameters, encrypted;
  util::Bytes input, decrypted;
  const std::string invalid =
      std::string("invalid encrypted key in ") + what;

  if (value.tag != der::TagSequence ||
      !readAlgorithm(keyReader, algorithm, parameters) ||
      !keyReader.next(encrypted) ||
      !der::readOctets(encrypted, der::TagOctetString, input))
    return fail(PKCS12_INVALID, invalid, error);

  const PKCS12Status status =
      decrypt(algorithm, parameters, input, decrypted, error);

  if (status != PKCS12_OK)
    return status;

  der::Reader decryptedReader(decrypted);
  der::Element keyInfo;

  if (!decryptedReader.read(der::TagSequence, keyInfo) ||
      !decryptedReader.atEnd())
    return hasMAC ? fail(PKCS12_INVALID, invalid, error)
                  : fail(PKCS12_WRONG_PASSWORD,
                         cannotDecrypt() + " (wrong password?)", error);

  key = decrypted;
  return PKCS12_OK;
}

PKCS12Status Reader::readEncryptedKey(const util::Bytes &info,
                                      int64_t &budget, util::Bytes &key,
                                      std::string &error) {
  der::Reader top(info);
  der::Element value;
  what = "the private key";
  iterationsLeft = budget;

  if (!top.read(der::TagSequence, value) || !top.atEnd())
    return fail(PKCS12_INVALID, "invalid encrypted private key", error);

  const PKCS12Status status = decryptKeyInfo(value, key, error);
  budget = iterationsLeft;
  return status;
}

} // unnamed namespace

PKCS12Status decryptPrivateKey(const util::Bytes &info,
                               const std::string &password, int64_t &budget,
                               util::Bytes &key, std::string &error) {
  std::vector<util::Bytes> keys, certificates;
  Reader reader(password, keys, certificates);
  return reader.readEncryptedKey(info, budget, key, error);
}

PKCS12Status decryptTraditionalKey(const std::string &dekInfo,
                                   const util::Bytes &data,
                                   const std::string &password,
                                   util::Bytes &key, std::string &error) {
  struct Cipher {
    const char *name;
    crypto::BlockCipher cipher;
    size_t keySize;
  };
  static const Cipher Ciphers[] = {{"AES-128-CBC", crypto::AES, 16},
                                   {"AES-192-CBC", crypto::AES, 24},
                                   {"AES-256-CBC", crypto::AES, 32},
                                   {"DES-EDE3-CBC", crypto::TRIPLE_DES, 24}};
  const size_t comma = dekInfo.find(',');
  const std::string name = dekInfo.substr(0, comma);
  const Cipher *found = nullptr;

  for (const Cipher &entry : Ciphers) {
    if (name == entry.name)
      found = &entry;
  }

  if (!found) {
    error = "the encryption " + name + " of the private key is not supported";
    return PKCS12_INVALID;
  }

  util::Bytes iv;

  if (comma == std::string::npos ||
      !util::fromHex(dekInfo.substr(comma + 1), iv) ||
      iv.size() != crypto::getBlockSize(found->cipher)) {
    error = "invalid DEK-Info of the encrypted private key";
    return PKCS12_INVALID;
  }

  // EVP_BytesToKey() of OpenSSL with MD5 and one iteration; the salt is the
  // first 8 bytes of the IV.
  util::Bytes derived, digest;

  while (derived.size() < found->keySize) {
    std::string input = util::toString(digest) + password;
    input.append(iv.begin(), iv.begin() + 8);
    digest = util::toBytes(crypto::md5(input));
    util::append(derived, digest);
  }

  derived.resize(found->keySize);
  util::Bytes output;
  std::string reason;

  if (!crypto::getBackend().decryptCBC(found->cipher, derived, iv, data,
                                       output, reason)) {
    error = "cannot decrypt the private key: " + reason;
    return PKCS12_INVALID;
  }

  der::Element sequence;
  const bool padded =
      removePadding(output, crypto::getBlockSize(found->cipher));
  der::Reader reader(output);

  if (!padded || !reader.read(der::TagSequence, sequence) || !reader.atEnd()) {
    error = "cannot decrypt the private key (wrong password?)";
    return PKCS12_WRONG_PASSWORD;
  }

  key = output;
  return PKCS12_OK;
}

PKCS12Status readPKCS12(const util::Bytes &file, const std::string &password,
                        std::vector<util::Bytes> &privateKeys,
                        std::vector<util::Bytes> &certificates,
                        std::string &error) {
  std::vector<util::Bytes> keys, certs;
  Reader reader(password, keys, certs);
  const PKCS12Status status = reader.read(file, error);

  if (status == PKCS12_OK) {
    privateKeys = keys;
    certificates = certs;
  }

  return status;
}

} // namespace x509
