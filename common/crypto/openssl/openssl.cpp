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

// The OpenSSL backend: OpenSSL 3.0 or later, and LibreSSL. The LibreSSL
// code is in the branches of #ifdef LIBRESSL_VERSION_NUMBER; LibreSSL has no
// providers and no OSSL_PARAM API, but has RC2 and 3DES built in.
//
// Deterministic ECDSA (RFC 6979) needs OpenSSL 3.2. Older versions and
// LibreSSL sign with a random nonce, which gives a valid signature that
// differs from the one of the builtin backend.

#include "common/crypto/crypto.h"

#include <mutex>
#include <utility>

#include <openssl/opensslv.h>

#ifdef LIBRESSL_VERSION_NUMBER
#define CODESIGN_LIBRESSL 1
#elif !defined(OPENSSL_VERSION_MAJOR) || OPENSSL_VERSION_MAJOR < 3
#error "the OpenSSL backend needs OpenSSL 3.0 or later, or LibreSSL"
#endif

#include <openssl/bn.h>
#include <openssl/crypto.h>
#include <openssl/ec.h>
#include <openssl/ecdsa.h>
#include <openssl/err.h>
#include <openssl/evp.h>
#include <openssl/obj_mac.h>
#include <openssl/rsa.h>

#ifndef CODESIGN_LIBRESSL
#include <openssl/core_names.h>
#include <openssl/param_build.h>
#include <openssl/provider.h>
#endif

namespace crypto {
namespace openssl {

namespace {

// Owners of OpenSSL objects; the deleters are the free functions of OpenSSL.
template <typename T, void (*freeFunction)(T *)> struct Deleter {
  void operator()(T *object) const { freeFunction(object); }
};

typedef std::unique_ptr<BIGNUM, Deleter<BIGNUM, BN_free>> BigNum;
typedef std::unique_ptr<BN_CTX, Deleter<BN_CTX, BN_CTX_free>> BigNumContext;
typedef std::unique_ptr<EVP_PKEY, Deleter<EVP_PKEY, EVP_PKEY_free>> PKey;
typedef std::unique_ptr<EVP_PKEY_CTX, Deleter<EVP_PKEY_CTX, EVP_PKEY_CTX_free>>
    PKeyContext;
typedef std::unique_ptr<EVP_MD_CTX, Deleter<EVP_MD_CTX, EVP_MD_CTX_free>>
    DigestContext;
typedef std::unique_ptr<EVP_CIPHER_CTX,
                        Deleter<EVP_CIPHER_CTX, EVP_CIPHER_CTX_free>>
    CipherContext;
#ifdef CODESIGN_LIBRESSL
typedef std::unique_ptr<RSA, Deleter<RSA, RSA_free>> RSAKey;
typedef std::unique_ptr<EC_KEY, Deleter<EC_KEY, EC_KEY_free>> ECKey;
#else
typedef std::unique_ptr<EVP_CIPHER, Deleter<EVP_CIPHER, EVP_CIPHER_free>>
    Cipher;
typedef std::unique_ptr<OSSL_PARAM_BLD,
                        Deleter<OSSL_PARAM_BLD, OSSL_PARAM_BLD_free>>
    ParamBuilder;
typedef std::unique_ptr<OSSL_PARAM, Deleter<OSSL_PARAM, OSSL_PARAM_free>>
    Params;
#endif
typedef std::unique_ptr<EC_GROUP, Deleter<EC_GROUP, EC_GROUP_free>> ECGroup;
typedef std::unique_ptr<EC_POINT, Deleter<EC_POINT, EC_POINT_free>> ECPoint;
typedef std::unique_ptr<ECDSA_SIG, Deleter<ECDSA_SIG, ECDSA_SIG_free>>
    ECDSASignature;

// Sets error to the reason of the oldest error in OpenSSL's queue, with
// what failed in front of it, and empties the queue.
bool fail(const char *what, std::string &error) {
  reportLibraryError();
  const unsigned long code = ERR_get_error();
  error = what;

  if (code) {
    const char *reason = ERR_reason_error_string(code);
    error += ": ";
    error += reason ? reason : "unknown OpenSSL error";
  }

  ERR_clear_error();
  return false;
}

const EVP_MD *getDigest(HashAlgorithm algorithm) {
  switch (algorithm) {
  case SHA1:
    return EVP_sha1();
  case SHA256:
    return EVP_sha256();
  case SHA384:
    return EVP_sha384();
  case SHA512:
    return EVP_sha512();
  case UNKNOWN_HASH_ALGORITHM:
    break;
  }

  return nullptr;
}

bool checkDigest(HashAlgorithm algorithm, size_t digestSize,
                 std::string &error) {
  if (!getDigest(algorithm)) {
    error = "unsupported hash algorithm";
    return false;
  }

  if (digestSize != getDigestSize(algorithm)) {
    error = std::string("the digest does not have the size of ") +
            getHashAlgorithmName(algorithm);
    return false;
  }

  return true;
}

BigNum toBigNum(const Bytes &value) {
  return BigNum(BN_bin2bn(value.data(), static_cast<int>(value.size()),
                          nullptr));
}

bool fromBigNum(const BIGNUM *number, size_t size, Bytes &value) {
  value.resize(size);
  return BN_bn2binpad(number, value.data(), static_cast<int>(size)) >= 0;
}

#ifndef CODESIGN_LIBRESSL

bool pushBigNum(OSSL_PARAM_BLD *builder, const char *name, const Bytes &value,
                std::vector<BigNum> &owned) {
  owned.push_back(toBigNum(value));
  return owned.back() &&
         OSSL_PARAM_BLD_push_BN(builder, name, owned.back().get());
}

// Makes an EVP_PKEY of the type "RSA" or "EC" from the parameters.
bool makeKey(const char *type, OSSL_PARAM_BLD *builder, int selection,
             PKey &key, std::string &error) {
  Params params(OSSL_PARAM_BLD_to_param(builder));
  PKeyContext context(EVP_PKEY_CTX_new_from_name(nullptr, type, nullptr));
  EVP_PKEY *result = nullptr;

  if (!params || !context || EVP_PKEY_fromdata_init(context.get()) <= 0 ||
      EVP_PKEY_fromdata(context.get(), &result, selection, params.get()) <= 0)
    return fail("cannot import the key", error);

  key.reset(result);
  return true;
}

bool makeRSAPrivateKey(const RSAPrivateKey &rsa, PKey &key,
                       std::string &error) {
  ParamBuilder builder(OSSL_PARAM_BLD_new());
  std::vector<BigNum> owned;

  if (!builder ||
      !pushBigNum(builder.get(), OSSL_PKEY_PARAM_RSA_N, rsa.modulus, owned) ||
      !pushBigNum(builder.get(), OSSL_PKEY_PARAM_RSA_E, rsa.publicExponent,
                  owned) ||
      !pushBigNum(builder.get(), OSSL_PKEY_PARAM_RSA_D, rsa.privateExponent,
                  owned) ||
      !pushBigNum(builder.get(), OSSL_PKEY_PARAM_RSA_FACTOR1, rsa.prime1,
                  owned) ||
      !pushBigNum(builder.get(), OSSL_PKEY_PARAM_RSA_FACTOR2, rsa.prime2,
                  owned) ||
      !pushBigNum(builder.get(), OSSL_PKEY_PARAM_RSA_EXPONENT1, rsa.exponent1,
                  owned) ||
      !pushBigNum(builder.get(), OSSL_PKEY_PARAM_RSA_EXPONENT2, rsa.exponent2,
                  owned) ||
      !pushBigNum(builder.get(), OSSL_PKEY_PARAM_RSA_COEFFICIENT1,
                  rsa.coefficient, owned))
    return fail("cannot import the RSA key", error);

  return makeKey("RSA", builder.get(), EVP_PKEY_KEYPAIR, key, error);
}

bool makeRSAPublicKey(const RSAPublicKey &rsa, PKey &key,
                      std::string &error) {
  ParamBuilder builder(OSSL_PARAM_BLD_new());
  std::vector<BigNum> owned;

  if (!builder ||
      !pushBigNum(builder.get(), OSSL_PKEY_PARAM_RSA_N, rsa.modulus, owned) ||
      !pushBigNum(builder.get(), OSSL_PKEY_PARAM_RSA_E, rsa.publicExponent,
                  owned))
    return fail("cannot import the RSA key", error);

  return makeKey("RSA", builder.get(), EVP_PKEY_PUBLIC_KEY, key, error);
}

#else // CODESIGN_LIBRESSL

// LibreSSL builds the keys from RSA and EC_KEY objects. RSA_set0_*() takes
// over the numbers only if it succeeds.
bool assignRSAKey(RSAKey &rsa, PKey &key, std::string &error) {
  PKey result(EVP_PKEY_new());

  if (!result || !EVP_PKEY_assign_RSA(result.get(), rsa.get()))
    return fail("cannot import the RSA key", error);

  // Owned by result now.
  rsa.release();
  key = std::move(result);
  return true;
}

bool makeRSAPrivateKey(const RSAPrivateKey &rsa, PKey &key,
                       std::string &error) {
  RSAKey result(RSA_new());
  BigNum n = toBigNum(rsa.modulus);
  BigNum e = toBigNum(rsa.publicExponent);
  BigNum d = toBigNum(rsa.privateExponent);
  BigNum p = toBigNum(rsa.prime1);
  BigNum q = toBigNum(rsa.prime2);
  BigNum dmp1 = toBigNum(rsa.exponent1);
  BigNum dmq1 = toBigNum(rsa.exponent2);
  BigNum iqmp = toBigNum(rsa.coefficient);

  if (!result || !n || !e || !d || !p || !q || !dmp1 || !dmq1 || !iqmp ||
      !RSA_set0_key(result.get(), n.get(), e.get(), d.get()))
    return fail("cannot import the RSA key", error);

  n.release();
  e.release();
  d.release();

  // LibreSSL 3.4 crashes with some of these, in BN_MONT_CTX_set().
  if (!BN_is_odd(p.get()) || !BN_is_odd(q.get()) || BN_is_one(p.get()) ||
      BN_is_one(q.get())) {
    error = "invalid RSA key: a factor is not an odd prime";
    return false;
  }

  if (!RSA_set0_factors(result.get(), p.get(), q.get()))
    return fail("cannot import the RSA key", error);

  p.release();
  q.release();

  if (!RSA_set0_crt_params(result.get(), dmp1.get(), dmq1.get(), iqmp.get()))
    return fail("cannot import the RSA key", error);

  dmp1.release();
  dmq1.release();
  iqmp.release();
  return assignRSAKey(result, key, error);
}

bool makeRSAPublicKey(const RSAPublicKey &rsa, PKey &key,
                      std::string &error) {
  RSAKey result(RSA_new());
  BigNum n = toBigNum(rsa.modulus);
  BigNum e = toBigNum(rsa.publicExponent);

  if (!result || !n || !e ||
      !RSA_set0_key(result.get(), n.get(), e.get(), nullptr))
    return fail("cannot import the RSA key", error);

  n.release();
  e.release();
  return assignRSAKey(result, key, error);
}

#endif // CODESIGN_LIBRESSL

int curveID(Curve curve) {
  return curve == P384 ? NID_secp384r1 : NID_X9_62_prime256v1;
}

bool checkCurve(Curve curve, std::string &error) {
  if (curve != P256 && curve != P384) {
    error = "unsupported elliptic curve";
    return false;
  }

  return true;
}

#ifndef CODESIGN_LIBRESSL

const char *curveName(Curve curve) {
  return curve == P384 ? "secp384r1" : "prime256v1";
}

// The uncompressed encoding of a point (SEC 1, 2.3.3): 0x04 || x || y.
bool encodePoint(const ECPublicKey &key, Bytes &point, std::string &error) {
  const size_t size = getCurveFieldSize(key.curve);
  BigNum x = toBigNum(key.x);
  BigNum y = toBigNum(key.y);
  Bytes paddedX, paddedY;

  if (!x || !y || !fromBigNum(x.get(), size, paddedX) ||
      !fromBigNum(y.get(), size, paddedY)) {
    error = "the public key is not a point of the curve";
    return false;
  }

  point.assign(1, 0x04);
  point.insert(point.end(), paddedX.begin(), paddedX.end());
  point.insert(point.end(), paddedY.begin(), paddedY.end());
  return true;
}

#endif // CODESIGN_LIBRESSL

// OpenSSL signs with a scalar of 0 or one beyond the order of the curve;
// such a key is invalid (SEC 1, 3.2.1).
bool checkScalar(Curve curve, const BIGNUM *scalar, std::string &error) {
  ECGroup group(EC_GROUP_new_by_curve_name(curveID(curve)));

  if (!group)
    return fail("cannot check the private key", error);

#ifdef CODESIGN_LIBRESSL
  // LibreSSL has no EC_GROUP_get0_order().
  BigNum order(BN_new());

  if (!order || !EC_GROUP_get_order(group.get(), order.get(), nullptr))
    return fail("cannot check the private key", error);

  const BIGNUM *limit = order.get();
#else
  const BIGNUM *limit = EC_GROUP_get0_order(group.get());
#endif

  if (BN_is_zero(scalar) || BN_cmp(scalar, limit) >= 0) {
    error = "the private key is out of range";
    return false;
  }

  return true;
}

bool makeECPrivateKey(const ECPrivateKey &ec, PKey &key, std::string &error) {
  BigNum scalar = toBigNum(ec.scalar);

  if (!scalar)
    return fail("cannot import the EC key", error);

  if (!checkScalar(ec.curve, scalar.get(), error))
    return false;

#ifdef CODESIGN_LIBRESSL
  ECKey result(EC_KEY_new_by_curve_name(curveID(ec.curve)));
  PKey pkey(EVP_PKEY_new());

  // EC_KEY_set_private_key() copies the scalar.
  if (!result || !pkey || !EC_KEY_set_private_key(result.get(), scalar.get()) ||
      !EVP_PKEY_assign_EC_KEY(pkey.get(), result.get()))
    return fail("cannot import the EC key", error);

  // Owned by pkey now.
  result.release();
  key = std::move(pkey);
  return true;
#else
  ParamBuilder builder(OSSL_PARAM_BLD_new());
  std::vector<BigNum> owned;

  if (!builder ||
      !OSSL_PARAM_BLD_push_utf8_string(builder.get(),
                                       OSSL_PKEY_PARAM_GROUP_NAME,
                                       curveName(ec.curve), 0) ||
      !pushBigNum(builder.get(), OSSL_PKEY_PARAM_PRIV_KEY, ec.scalar, owned))
    return fail("cannot import the EC key", error);

  return makeKey("EC", builder.get(), EVP_PKEY_KEYPAIR, key, error);
#endif
}

bool makeECPublicKey(const ECPublicKey &ec, PKey &key, std::string &error) {
#ifdef CODESIGN_LIBRESSL
  ECKey result(EC_KEY_new_by_curve_name(curveID(ec.curve)));
  PKey pkey(EVP_PKEY_new());
  BigNum x = toBigNum(ec.x);
  BigNum y = toBigNum(ec.y);

  if (!result || !pkey || !x || !y ||
      !EC_KEY_set_public_key_affine_coordinates(result.get(), x.get(),
                                                y.get()) ||
      !EVP_PKEY_assign_EC_KEY(pkey.get(), result.get()))
    return fail("cannot import the EC key", error);

  // Owned by pkey now.
  result.release();
  key = std::move(pkey);
  return true;
#else
  const char *name = curveName(ec.curve);
  Bytes point;

  if (!encodePoint(ec, point, error))
    return false;

  ParamBuilder builder(OSSL_PARAM_BLD_new());

  if (!builder ||
      !OSSL_PARAM_BLD_push_utf8_string(builder.get(),
                                       OSSL_PKEY_PARAM_GROUP_NAME,
                                       name, 0) ||
      !OSSL_PARAM_BLD_push_octet_string(builder.get(),
                                        OSSL_PKEY_PARAM_PUB_KEY, point.data(),
                                        point.size()))
    return fail("cannot import the EC key", error);

  return makeKey("EC", builder.get(), EVP_PKEY_PUBLIC_KEY, key, error);
#endif
}

PKeyContext newKeyContext(EVP_PKEY *key) {
#ifdef CODESIGN_LIBRESSL
  return PKeyContext(EVP_PKEY_CTX_new(key, nullptr));
#else
  return PKeyContext(EVP_PKEY_CTX_new_from_pkey(nullptr, key, nullptr));
#endif
}

// Signs the digest with EVP_PKEY_sign(); for RSA with PKCS#1 v1.5 padding,
// for EC with the nonce of RFC 6979 if OpenSSL has it.
bool signDigest(EVP_PKEY *key, bool rsa, HashAlgorithm algorithm,
                const uint8_t *digest, size_t digestSize, Bytes &signature,
                std::string &error) {
  PKeyContext context(newKeyContext(key));

  if (!context || EVP_PKEY_sign_init(context.get()) <= 0 ||
      (rsa && EVP_PKEY_CTX_set_rsa_padding(context.get(),
                                           RSA_PKCS1_PADDING) <= 0) ||
      EVP_PKEY_CTX_set_signature_md(context.get(), getDigest(algorithm)) <= 0)
    return fail("cannot set up the signature", error);

#ifdef OSSL_SIGNATURE_PARAM_NONCE_TYPE
  if (!rsa) {
    unsigned int deterministic = 1;
    const OSSL_PARAM params[] = {
        OSSL_PARAM_construct_uint(OSSL_SIGNATURE_PARAM_NONCE_TYPE,
                                  &deterministic),
        OSSL_PARAM_construct_end()};

    if (EVP_PKEY_CTX_set_params(context.get(), params) <= 0)
      return fail("cannot set up the signature", error);
  }
#endif

  size_t size = 0;

  if (EVP_PKEY_sign(context.get(), nullptr, &size, digest, digestSize) <= 0)
    return fail("cannot sign", error);

  signature.resize(size);

  if (EVP_PKEY_sign(context.get(), signature.data(), &size, digest,
                    digestSize) <= 0)
    return fail("cannot sign", error);

  signature.resize(size);
  return true;
}

bool verifyDigest(EVP_PKEY *key, bool rsa, HashAlgorithm algorithm,
                  const uint8_t *digest, size_t digestSize,
                  const Bytes &signature, std::string &error) {
  PKeyContext context(newKeyContext(key));

  if (!context || EVP_PKEY_verify_init(context.get()) <= 0 ||
      (rsa && EVP_PKEY_CTX_set_rsa_padding(context.get(),
                                           RSA_PKCS1_PADDING) <= 0) ||
      EVP_PKEY_CTX_set_signature_md(context.get(), getDigest(algorithm)) <= 0)
    return fail("cannot set up the verification", error);

  const int result = EVP_PKEY_verify(context.get(), signature.data(),
                                     signature.size(), digest, digestSize);

  if (result != 1) {
    ERR_clear_error();
    error = "the signature does not match";
    return false;
  }

  return true;
}

#ifdef CODESIGN_LIBRESSL
// The ciphers are static objects; there is nothing to free.
struct NoDelete {
  void operator()(const EVP_CIPHER *) const {}
};
typedef std::unique_ptr<const EVP_CIPHER, NoDelete> Cipher;

Cipher fetchCipher(const char *name) {
  return Cipher(EVP_get_cipherbyname(name));
}
#else
Cipher fetchCipher(const char *name) {
  return Cipher(EVP_CIPHER_fetch(nullptr, name, nullptr));
}
#endif

class OpenSSLHasher : public Hasher {
public:
  explicit OpenSSLHasher(HashAlgorithm algorithm)
      : algorithm(algorithm), context(EVP_MD_CTX_new()) {
    reset();
  }

  HashAlgorithm getAlgorithm() const override { return algorithm; }

  void update(const void *data, size_t size) override {
    if (size)
      check(EVP_DigestUpdate(context.get(), data, size));
  }

  void finish(uint8_t *digest) override {
    check(EVP_DigestFinal_ex(context.get(), digest, nullptr));
    reset();
  }

private:
  void reset() {
    check(context && EVP_DigestInit_ex(context.get(), getDigest(algorithm),
                                       nullptr));
  }

  // The digests fail if no provider of OpenSSL offers them, for example
  // with an OPENSSL_CONF that loads other providers only.
  static void check(int ok) {
    if (!ok) {
      std::string error;
      fail("OpenSSL cannot compute the hash", error);
      exitWithLibraryError(error);
    }
  }

  HashAlgorithm algorithm;
  DigestContext context;
};

class OpenSSLBackend : public Backend {
public:
  const char *getName() const override { return "openssl"; }

  std::string getLibraryVersion() const override {
    return OpenSSL_version(OPENSSL_VERSION);
  }

  std::unique_ptr<Hasher> createHasher(
      HashAlgorithm algorithm) const override {
    if (!getDigest(algorithm))
      return std::unique_ptr<Hasher>();

    return std::unique_ptr<Hasher>(new OpenSSLHasher(algorithm));
  }

  bool signRSA(const RSAPrivateKey &rsa, HashAlgorithm algorithm,
               const uint8_t *digest, size_t digestSize, Bytes &signature,
               std::string &error) const override {
    PKey key;

    Bytes result;

    if (!checkDigest(algorithm, digestSize, error) ||
        !checkRSAPublicKey({rsa.modulus, rsa.publicExponent}, error) ||
        !makeRSAPrivateKey(rsa, key, error) ||
        !signDigest(key.get(), /*rsa=*/true, algorithm, digest, digestSize,
                    result, error))
      return false;

    // OpenSSL checks the result of the CRT values and falls back to d, but
    // does not check what d gives. Never return a signature that does not
    // verify.
    std::string reason;

    if (!verifyDigest(key.get(), /*rsa=*/true, algorithm, digest, digestSize,
                      result, reason)) {
      error = "invalid RSA key: it does not make valid signatures";
      return false;
    }

    signature = result;
    return true;
  }

  bool verifyRSA(const RSAPublicKey &rsa, HashAlgorithm algorithm,
                 const uint8_t *digest, size_t digestSize,
                 const Bytes &signature, std::string &error) const override {
    PKey key;

    return checkDigest(algorithm, digestSize, error) &&
           checkRSAPublicKey(rsa, error) &&
           makeRSAPublicKey(rsa, key, error) &&
           verifyDigest(key.get(), /*rsa=*/true, algorithm, digest,
                        digestSize, signature, error);
  }

  bool signECDSA(const ECPrivateKey &ec, HashAlgorithm algorithm,
                 const uint8_t *digest, size_t digestSize, Bytes &signature,
                 std::string &error) const override {
    PKey key;
    Bytes der;

    if (!checkDigest(algorithm, digestSize, error) ||
        !checkCurve(ec.curve, error) || !makeECPrivateKey(ec, key, error) ||
        !signDigest(key.get(), /*rsa=*/false, algorithm, digest, digestSize,
                    der, error))
      return false;

    const unsigned char *p = der.data();
    ECDSASignature parsed(
        d2i_ECDSA_SIG(nullptr, &p, static_cast<long>(der.size())));
    const BIGNUM *r = nullptr;
    const BIGNUM *s = nullptr;
    const size_t size = getCurveFieldSize(ec.curve);
    Bytes rBytes, sBytes;

    if (!parsed)
      return fail("cannot read the ECDSA signature", error);

    ECDSA_SIG_get0(parsed.get(), &r, &s);

    if (!fromBigNum(r, size, rBytes) || !fromBigNum(s, size, sBytes))
      return fail("cannot read the ECDSA signature", error);

    signature = rBytes;
    signature.insert(signature.end(), sBytes.begin(), sBytes.end());
    return true;
  }

  bool verifyECDSA(const ECPublicKey &ec, HashAlgorithm algorithm,
                   const uint8_t *digest, size_t digestSize,
                   const Bytes &signature, std::string &error) const override {
    if (!checkDigest(algorithm, digestSize, error) ||
        !checkCurve(ec.curve, error))
      return false;

    if (!isOnCurve(ec)) {
      error = "the public key is not a point of the curve";
      return false;
    }

    const size_t size = getCurveFieldSize(ec.curve);

    if (signature.size() != 2 * size) {
      error = "the signature does not match";
      return false;
    }

    ECDSASignature sig(ECDSA_SIG_new());
    BigNum r(BN_bin2bn(signature.data(), static_cast<int>(size), nullptr));
    BigNum s(BN_bin2bn(signature.data() + size, static_cast<int>(size),
                       nullptr));

    if (!sig || !r || !s || !ECDSA_SIG_set0(sig.get(), r.get(), s.get()))
      return fail("cannot read the ECDSA signature", error);

    // Owned by sig now.
    r.release();
    s.release();

    unsigned char *der = nullptr;
    const int derSize = i2d_ECDSA_SIG(sig.get(), &der);

    if (derSize <= 0)
      return fail("cannot encode the ECDSA signature", error);

    const Bytes encoded(der, der + derSize);
    OPENSSL_free(der);
    PKey key;

    return makeECPublicKey(ec, key, error) &&
           verifyDigest(key.get(), /*rsa=*/false, algorithm, digest,
                        digestSize, encoded, error);
  }

  bool deriveECPublicKey(const ECPrivateKey &ec, ECPublicKey &publicKey,
                         std::string &error) const override {
    if (!checkCurve(ec.curve, error))
      return false;

    ECGroup group(EC_GROUP_new_by_curve_name(curveID(ec.curve)));
    BigNumContext context(BN_CTX_new());
    BigNum scalar = toBigNum(ec.scalar);
    BigNum x(BN_new());
    BigNum y(BN_new());

    if (!group || !context || !scalar || !x || !y)
      return fail("cannot derive the public key", error);

    if (!checkScalar(ec.curve, scalar.get(), error))
      return false;

    ECPoint point(EC_POINT_new(group.get()));
    const size_t size = getCurveFieldSize(ec.curve);

    if (!point ||
        !EC_POINT_mul(group.get(), point.get(), scalar.get(), nullptr,
                      nullptr, context.get()) ||
        !EC_POINT_get_affine_coordinates(group.get(), point.get(), x.get(),
                                         y.get(), context.get()) ||
        !fromBigNum(x.get(), size, publicKey.x) ||
        !fromBigNum(y.get(), size, publicKey.y))
      return fail("cannot derive the public key", error);

    publicKey.curve = ec.curve;
    return true;
  }

  bool decryptCBC(BlockCipher cipher, const Bytes &key, const Bytes &iv,
                  const Bytes &input, Bytes &output,
                  std::string &error) const override {
    const size_t blockSize = getBlockSize(cipher);
    const char *name = nullptr;

    if (cipher == AES && key.size() == 16)
      name = "AES-128-CBC";
    else if (cipher == AES && key.size() == 24)
      name = "AES-192-CBC";
    else if (cipher == AES && key.size() == 32)
      name = "AES-256-CBC";
    else if (cipher == TRIPLE_DES && key.size() == 24)
      name = "DES-EDE3-CBC";
    else if (cipher == RC2 && !key.empty() && key.size() <= 128)
      name = "RC2-CBC";

    if (!name) {
      error = "unsupported cipher or key size";
      return false;
    }

    if (iv.size() != blockSize || input.size() % blockSize) {
      error = "the input or the initialization vector does not fit the "
              "block size";
      return false;
    }

#ifndef CODESIGN_LIBRESSL
    if (cipher == RC2)
      loadLegacyProvider();
#endif

    Cipher implementation(fetchCipher(name));

    if (!implementation)
      return fail(cipher == RC2 ? "RC2 needs the legacy provider of OpenSSL"
                                : "cannot load the cipher",
                  error);

    CipherContext context(EVP_CIPHER_CTX_new());
    const int keyBits = static_cast<int>(key.size() * 8);

    if (!context ||
        !EVP_DecryptInit_ex(context.get(), implementation.get(), nullptr,
                            nullptr, nullptr) ||
        !EVP_CIPHER_CTX_set_key_length(context.get(),
                                       static_cast<int>(key.size())) ||
        (cipher == RC2 &&
         EVP_CIPHER_CTX_ctrl(context.get(), EVP_CTRL_SET_RC2_KEY_BITS,
                             keyBits, nullptr) <= 0) ||
        !EVP_DecryptInit_ex(context.get(), nullptr, nullptr, key.data(),
                            iv.data()) ||
        !EVP_CIPHER_CTX_set_padding(context.get(), 0))
      return fail("cannot set up the cipher", error);

    Bytes result(input.size() + blockSize);
    int size = 0;
    int finalSize = 0;

    if (!EVP_DecryptUpdate(context.get(), result.data(), &size, input.data(),
                           static_cast<int>(input.size())) ||
        !EVP_DecryptFinal_ex(context.get(), result.data() + size, &finalSize))
      return fail("cannot decrypt", error);

    result.resize(static_cast<size_t>(size + finalSize));
    output = result;
    return true;
  }

private:
  static bool isOnCurve(const ECPublicKey &ec) {
    ECGroup group(EC_GROUP_new_by_curve_name(curveID(ec.curve)));
    BigNumContext context(BN_CTX_new());
    BigNum x = toBigNum(ec.x);
    BigNum y = toBigNum(ec.y);

    if (!group || !context || !x || !y)
      return false;

    ECPoint point(EC_POINT_new(group.get()));
    const bool onCurve =
        point &&
        EC_POINT_set_affine_coordinates(group.get(), point.get(), x.get(),
                                        y.get(), context.get()) &&
        EC_POINT_is_on_curve(group.get(), point.get(), context.get()) == 1;
    ERR_clear_error();
    return onCurve;
  }

#ifndef CODESIGN_LIBRESSL
  // PKCS#12 files from macOS encrypt their certificates with RC2, which
  // OpenSSL 3 has only in its legacy provider. Loading a provider by hand
  // turns off the implicit default provider, so both are loaded.
  static void loadLegacyProvider() {
    static std::once_flag once;

    std::call_once(once, [] {
      OSSL_PROVIDER_try_load(nullptr, "legacy", /*retain_fallbacks=*/1);
      OSSL_PROVIDER_try_load(nullptr, "default", /*retain_fallbacks=*/1);
      ERR_clear_error();
    });
  }
#endif
};

} // unnamed namespace

const Backend &getBackend() {
  static const OpenSSLBackend Instance;
  return Instance;
}

bool checkLibraryVersion(std::string &error) {
  const std::string version = OpenSSL_version(OPENSSL_VERSION);
#ifdef CODESIGN_LIBRESSL
  // Every release may change the interface of the library.
  const bool same = version == LIBRESSL_VERSION_TEXT;
#else
  const bool same = version.compare(0, 8, "OpenSSL ") == 0 &&
                    OpenSSL_version_num() >> 28 == OPENSSL_VERSION_MAJOR;
#endif

  if (!same)
    error = "the headers are those of " OPENSSL_VERSION_TEXT
            ", but the library is " + version;

  return same;
}

} // namespace openssl
} // namespace crypto
