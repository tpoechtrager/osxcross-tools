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

// RSASSA-PKCS1-v1_5 (RFC 8017, 8.2).

#include "common/crypto/builtin/backend.h"

#include "common/crypto/builtin/bignum.h"

#include <algorithm>
#include <string>

namespace crypto {
namespace builtin {

namespace {

// The DER encoding of DigestInfo up to the digest (RFC 8017, 9.2, note 1).
const uint8_t Sha1Prefix[] = {0x30, 0x21, 0x30, 0x09, 0x06, 0x05, 0x2b,
                              0x0e, 0x03, 0x02, 0x1a, 0x05, 0x00, 0x04,
                              0x14};
const uint8_t Sha256Prefix[] = {0x30, 0x31, 0x30, 0x0d, 0x06, 0x09, 0x60,
                                0x86, 0x48, 0x01, 0x65, 0x03, 0x04, 0x02,
                                0x01, 0x05, 0x00, 0x04, 0x20};
const uint8_t Sha384Prefix[] = {0x30, 0x41, 0x30, 0x0d, 0x06, 0x09, 0x60,
                                0x86, 0x48, 0x01, 0x65, 0x03, 0x04, 0x02,
                                0x02, 0x05, 0x00, 0x04, 0x30};
const uint8_t Sha512Prefix[] = {0x30, 0x51, 0x30, 0x0d, 0x06, 0x09, 0x60,
                                0x86, 0x48, 0x01, 0x65, 0x03, 0x04, 0x02,
                                0x03, 0x05, 0x00, 0x04, 0x40};

const char *const InvalidSignatureKey =
    "invalid RSA key: it does not make valid signatures";

BigNum toBigNum(const Bytes &bytes) {
  return BigNum::fromBytes(bytes.data(), bytes.size());
}

// EMSA-PKCS1-v1_5-ENCODE (RFC 8017, 9.2) into 'size' bytes:
// 0x00 0x01 0xff ... 0xff 0x00 DigestInfo.
bool encode(HashAlgorithm algorithm, const uint8_t *digest,
            size_t digestSize, size_t size, Bytes &encoded,
            std::string &error) {
  const uint8_t *prefix;
  size_t prefixSize;

  switch (algorithm) {
  case SHA1:
    prefix = Sha1Prefix;
    prefixSize = sizeof(Sha1Prefix);
    break;
  case SHA256:
    prefix = Sha256Prefix;
    prefixSize = sizeof(Sha256Prefix);
    break;
  case SHA384:
    prefix = Sha384Prefix;
    prefixSize = sizeof(Sha384Prefix);
    break;
  default:
    prefix = Sha512Prefix;
    prefixSize = sizeof(Sha512Prefix);
    break;
  }

  const size_t infoSize = prefixSize + digestSize;

  // At least eight bytes of 0xff padding.
  if (size < infoSize + 11) {
    error = "the RSA modulus is too short for a " +
            std::string(getHashAlgorithmName(algorithm)) + " signature";
    return false;
  }

  encoded.assign(size, 0xff);
  encoded[0] = 0x00;
  encoded[1] = 0x01;
  encoded[size - infoSize - 1] = 0x00;
  std::copy(prefix, prefix + prefixSize, encoded.end() - infoSize);
  std::copy(digest, digest + digestSize, encoded.end() - digestSize);
  return true;
}

// Checks n and e and returns the size of the modulus in bytes, or 0.
size_t checkPublicKey(const BigNum &n, const BigNum &e, std::string &error) {
  if (!n.isOdd()) {
    error = "invalid RSA key: the modulus is even";
    return 0;
  }

  // RFC 8017, 3.1: 3 <= e <= n - 1.
  if (e.bitLength() < 2 || !(e < n)) {
    error = "invalid RSA key: the public exponent is out of range";
    return 0;
  }

  return n.byteLength();
}

// Whether p or q can be a factor of n and a modulus for Montgomery, which
// must be odd and greater than 1.
bool isFactorCandidate(const BigNum &value, const BigNum &n) {
  return value.isOdd() && value.bitLength() > 1 && value < n;
}

// RSASP1 with the CRT values (RFC 8017, 5.2.1, case 2b). Returns false if
// the key has no usable CRT values.
bool signCRT(const RSAPrivateKey &key, const BigNum &n, const BigNum &m,
             BigNum &s) {
  BigNum p = toBigNum(key.prime1), q = toBigNum(key.prime2);

  if (!isFactorCandidate(p, n) || !isFactorCandidate(q, n))
    return false;

  Montgomery modP(p), modQ(q);
  BigNum s1 = modP.power(m, toBigNum(key.exponent1));
  BigNum s2 = modQ.power(m, toBigNum(key.exponent2));

  // h = (s1 - s2) * qInv mod p
  BigNum s2ModP = BigNum::mod(s2, p);
  BigNum difference =
      s1 < s2ModP ? BigNum::subtract(BigNum::add(s1, p), s2ModP)
                  : BigNum::subtract(s1, s2ModP);
  BigNum h = modP.multiply(difference, toBigNum(key.coefficient));

  s = BigNum::add(s2, BigNum::multiply(q, h));
  return true;
}

} // unnamed namespace

bool BuiltinBackend::signRSA(const RSAPrivateKey &key,
                             HashAlgorithm algorithm, const uint8_t *digest,
                             size_t digestSize, Bytes &signature,
                             std::string &error) const {
  if (!checkDigest(algorithm, digestSize, error))
    return false;

  if (!checkRSAPublicKey({key.modulus, key.publicExponent}, error))
    return false;

  BigNum n = toBigNum(key.modulus), e = toBigNum(key.publicExponent);
  const size_t size = checkPublicKey(n, e, error);

  if (!size)
    return false;

  Bytes encoded;

  if (!encode(algorithm, digest, digestSize, size, encoded, error))
    return false;

  BigNum m = BigNum::fromBytes(encoded.data(), encoded.size());
  Montgomery modN(n);
  BigNum s;

  // Like OpenSSL, check the CRT result with the public exponent and fall
  // back to d if it does not match, so that a key with wrong CRT values
  // gives the same signature as with d alone.
  if (!signCRT(key, n, m, s) || !(s < n) || modN.power(s, e) != m) {
    BigNum d = toBigNum(key.privateExponent);

    if (d.isZero()) {
      error = "invalid RSA key: the CRT values do not match the modulus "
              "and the private exponent is missing";
      return false;
    }

    s = modN.power(m, d);

    // Never return a signature that does not verify.
    if (modN.power(s, e) != m) {
      error = InvalidSignatureKey;
      return false;
    }
  }

  signature.resize(size);
  s.toBytes(signature.data(), size);
  return true;
}

bool BuiltinBackend::verifyRSA(const RSAPublicKey &key,
                               HashAlgorithm algorithm,
                               const uint8_t *digest, size_t digestSize,
                               const Bytes &signature,
                               std::string &error) const {
  if (!checkDigest(algorithm, digestSize, error))
    return false;

  if (!checkRSAPublicKey(key, error))
    return false;

  BigNum n = toBigNum(key.modulus), e = toBigNum(key.publicExponent);
  const size_t size = checkPublicKey(n, e, error);

  if (!size)
    return false;

  // RFC 8017, 8.2.2, step 1.
  if (signature.size() != size) {
    error = "invalid RSA signature: it has " +
            std::to_string(signature.size()) + " bytes instead of " +
            std::to_string(size);
    return false;
  }

  BigNum s = toBigNum(signature);

  // RSAVP1 (RFC 8017, 5.2.2).
  if (!(s < n)) {
    error = "invalid RSA signature: the value is not less than the modulus";
    return false;
  }

  Bytes expected, actual(size);

  if (!encode(algorithm, digest, digestSize, size, expected, error))
    return false;

  Montgomery(n).power(s, e).toBytes(actual.data(), size);

  if (actual != expected) {
    error = "invalid RSA signature";
    return false;
  }

  return true;
}

} // namespace builtin
} // namespace crypto
