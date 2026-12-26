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

// ECDSA (FIPS 186-5, 6.4) on P-256 and P-384 with the deterministic nonce of
// RFC 6979.

#include "common/crypto/builtin/backend.h"

#include "common/crypto/builtin/hmac.h"
#include "common/crypto/builtin/prime-curve.h"

#include <algorithm>
#include <string>

namespace crypto {
namespace builtin {

namespace {

bool checkCurve(Curve curve, std::string &error) {
  if (curve != P256 && curve != P384) {
    error = "unsupported elliptic curve";
    return false;
  }

  return true;
}

const PrimeCurve &getPrimeCurve(Curve curve) {
  return curve == P384 ? PrimeCurve::p384() : PrimeCurve::p256();
}

// bits2int (RFC 6979, 2.3.2): the leftmost bits, as many as the order has.
// The orders and digests have whole bytes, so no bit shift is needed.
BigNum bitsToInt(Curve curve, const uint8_t *data, size_t size) {
  return BigNum::fromBytes(data, std::min(size, getCurveFieldSize(curve)));
}

// int2octets (RFC 6979, 2.3.3); the order has as many bytes as the field.
Bytes intToOctets(Curve curve, const BigNum &value) {
  Bytes bytes(getCurveFieldSize(curve));
  value.toBytes(bytes.data(), bytes.size());
  return bytes;
}

// Reads the private scalar and checks 1 <= d < n.
bool getPrivateScalar(const ECPrivateKey &key, BigNum &d,
                      std::string &error) {
  if (!checkCurve(key.curve, error))
    return false;

  d = BigNum::fromBytes(key.scalar.data(), key.scalar.size());

  if (d.isZero() || !(d < getPrimeCurve(key.curve).getOrder())) {
    error = "invalid EC private key: the scalar is out of range";
    return false;
  }

  return true;
}

// The HMAC_DRBG of RFC 6979, 3.2, steps b to h.
class NonceGenerator {
public:
  NonceGenerator(Curve curve, HashAlgorithm algorithm,
                 const BigNum &privateKey,
                 const uint8_t *digest, size_t digestSize);
  // The next candidate k with 1 <= k < n.
  BigNum next();

private:
  // HMAC_K(V || separator || seed); 'separator' < 0 omits it and 'seed'.
  Bytes mac(const Bytes &key, int separator) const;

  Curve curve;
  HashAlgorithm macAlgorithm;
  // int2octets(x) || bits2octets(h1).
  Bytes seed;
  Bytes k, v;
  bool started;
};

NonceGenerator::NonceGenerator(Curve curve, HashAlgorithm algorithm,
                               const BigNum &privateKey,
                               const uint8_t *digest, size_t digestSize)
    : curve(curve), macAlgorithm(algorithm), started(false) {
  const BigNum &order = getPrimeCurve(curve).getOrder();
  // bits2octets (2.3.4): bits2int, reduced modulo n once.
  BigNum h = bitsToInt(curve, digest, digestSize);

  if (!(h < order))
    h = BigNum::subtract(h, order);

  seed = intToOctets(curve, privateKey);
  Bytes hBytes = intToOctets(curve, h);
  seed.insert(seed.end(), hBytes.begin(), hBytes.end());

  const size_t hashSize = getDigestSize(algorithm);
  v.assign(hashSize, 0x01);
  k.assign(hashSize, 0x00);
  k = mac(k, 0x00);
  v = mac(k, -1);
  k = mac(k, 0x01);
  v = mac(k, -1);
}

BigNum NonceGenerator::next() {
  const BigNum &order = getPrimeCurve(curve).getOrder();

  for (;;) {
    if (started) {
      k = mac(k, 0x00);
      v = mac(k, -1);
    }

    started = true;
    Bytes t;

    while (t.size() < getCurveFieldSize(curve)) {
      v = mac(k, -1);
      t.insert(t.end(), v.begin(), v.end());
    }

    BigNum candidate = bitsToInt(curve, t.data(), t.size());

    if (!candidate.isZero() && candidate < order)
      return candidate;
  }
}

Bytes NonceGenerator::mac(const Bytes &key, int separator) const {
  Hmac hmac(macAlgorithm, key.data(), key.size());
  hmac.update(v);

  if (separator >= 0) {
    uint8_t byte = uint8_t(separator);
    hmac.update(&byte, 1);
    hmac.update(seed);
  }

  return hmac.finish();
}

} // unnamed namespace

bool BuiltinBackend::signECDSA(const ECPrivateKey &key,
                               HashAlgorithm algorithm,
                               const uint8_t *digest, size_t digestSize,
                               Bytes &signature, std::string &error) const {
  BigNum d;

  if (!checkDigest(algorithm, digestSize, error) ||
      !getPrivateScalar(key, d, error))
    return false;

  const PrimeCurve &curve = getPrimeCurve(key.curve);
  const Montgomery &modN = curve.getOrderArithmetic();
  const BigNum e = bitsToInt(key.curve, digest, digestSize);
  NonceGenerator nonces(key.curve, algorithm, d, digest, digestSize);
  BigNum r, s;

  // RFC 6979, 3.4: if r or s is zero, take the next k.
  do {
    BigNum k = nonces.next(), x, y;
    curve.multiplyBase(k, x, y);
    r = BigNum::mod(x, curve.getOrder());

    if (r.isZero())
      continue;

    // s = k^-1 * (e + r * d) mod n
    BigNum sum = BigNum::add(e, modN.multiply(r, d));
    s = modN.multiply(modN.inversePrime(k), sum);
  } while (r.isZero() || s.isZero());

  Bytes rBytes = intToOctets(key.curve, r), sBytes = intToOctets(key.curve, s);
  signature = rBytes;
  signature.insert(signature.end(), sBytes.begin(), sBytes.end());
  return true;
}

bool BuiltinBackend::verifyECDSA(const ECPublicKey &key,
                                 HashAlgorithm algorithm,
                                 const uint8_t *digest, size_t digestSize,
                                 const Bytes &signature,
                                 std::string &error) const {
  if (!checkDigest(algorithm, digestSize, error) ||
      !checkCurve(key.curve, error))
    return false;

  const size_t size = getCurveFieldSize(key.curve);
  const PrimeCurve &curve = getPrimeCurve(key.curve);
  const BigNum &n = curve.getOrder();
  BigNum qx = BigNum::fromBytes(key.x.data(), key.x.size());
  BigNum qy = BigNum::fromBytes(key.y.data(), key.y.size());

  if (!curve.isOnCurve(qx, qy)) {
    error = "invalid EC public key: the point is not on the curve";
    return false;
  }

  if (signature.size() != 2 * size) {
    error = "invalid ECDSA signature: it has " +
            std::to_string(signature.size()) + " bytes instead of " +
            std::to_string(2 * size);
    return false;
  }

  BigNum r = BigNum::fromBytes(signature.data(), size);
  BigNum s = BigNum::fromBytes(signature.data() + size, size);

  if (r.isZero() || !(r < n) || s.isZero() || !(s < n)) {
    error = "invalid ECDSA signature: r or s is out of range";
    return false;
  }

  // FIPS 186-5, 6.4.2.
  const Montgomery &modN = curve.getOrderArithmetic();
  BigNum w = modN.inversePrime(s);
  BigNum z = BigNum::fromBytes(digest, std::min(digestSize, size));
  BigNum u1 = modN.multiply(z, w);
  BigNum u2 = modN.multiply(r, w);
  BigNum x, y;

  if (!curve.multiplyAdd(u1, u2, qx, qy, x, y) ||
      BigNum::mod(x, n) != r) {
    error = "invalid ECDSA signature";
    return false;
  }

  return true;
}

bool BuiltinBackend::deriveECPublicKey(const ECPrivateKey &key,
                                       ECPublicKey &publicKey,
                                       std::string &error) const {
  BigNum d, x, y;

  if (!getPrivateScalar(key, d, error))
    return false;

  // d < n, so d * G is never the point at infinity.
  getPrimeCurve(key.curve).multiplyBase(d, x, y);
  publicKey.curve = key.curve;
  publicKey.x = intToOctets(key.curve, x);
  publicKey.y = intToOctets(key.curve, y);
  return true;
}

} // namespace builtin
} // namespace crypto
