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

// The OpenSSL backend (OpenSSL 3.0 or later). Deterministic ECDSA (RFC 6979)
// needs OpenSSL 3.2; older versions sign with a random nonce, which gives a
// valid signature that differs from the one of the builtin backend.

#include "crypto/crypto.h"

#include <mutex>

#include <openssl/bn.h>
#include <openssl/core_names.h>
#include <openssl/ec.h>
#include <openssl/err.h>
#include <openssl/evp.h>
#include <openssl/obj_mac.h>
#include <openssl/param_build.h>
#include <openssl/pkcs12.h>
#include <openssl/provider.h>
#include <openssl/rsa.h>
#include <openssl/x509.h>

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
typedef std::unique_ptr<EVP_CIPHER, Deleter<EVP_CIPHER, EVP_CIPHER_free>>
    Cipher;
typedef std::unique_ptr<OSSL_PARAM_BLD,
                        Deleter<OSSL_PARAM_BLD, OSSL_PARAM_BLD_free>>
    ParamBuilder;
typedef std::unique_ptr<OSSL_PARAM, Deleter<OSSL_PARAM, OSSL_PARAM_free>>
    Params;
typedef std::unique_ptr<EC_GROUP, Deleter<EC_GROUP, EC_GROUP_free>> ECGroup;
typedef std::unique_ptr<EC_POINT, Deleter<EC_POINT, EC_POINT_free>> ECPoint;
typedef std::unique_ptr<ECDSA_SIG, Deleter<ECDSA_SIG, ECDSA_SIG_free>>
    ECDSASignature;
typedef std::unique_ptr<PKCS12, Deleter<PKCS12, PKCS12_free>> PKCS12File;
typedef std::unique_ptr<X509, Deleter<X509, X509_free>> Certificate;
typedef std::unique_ptr<PKCS8_PRIV_KEY_INFO,
                        Deleter<PKCS8_PRIV_KEY_INFO, PKCS8_PRIV_KEY_INFO_free>>
    PrivateKeyInfo;

void freeCertificateStack(STACK_OF(X509) *stack) {
  sk_X509_pop_free(stack, X509_free);
}

typedef std::unique_ptr<STACK_OF(X509),
                        Deleter<STACK_OF(X509), freeCertificateStack>>
    CertificateStack;

// Sets error to the reason of the oldest error in OpenSSL's queue, with
// what failed in front of it, and empties the queue.
bool fail(const char *what, std::string &error) {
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

const char *const CurveNameP256 = "prime256v1";

const EVP_MD *getDigest(HashAlgorithm algorithm) {
  switch (algorithm) {
  case SHA1:
    return EVP_sha1();
  case SHA256:
    return EVP_sha256();
  case SHA384:
    return EVP_sha384();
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

bool checkCurve(Curve curve, std::string &error) {
  if (curve != P256) {
    error = "unsupported elliptic curve";
    return false;
  }

  return true;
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

// OpenSSL signs with a scalar of 0 or one beyond the order of the curve;
// such a key is invalid (SEC 1, 3.2.1).
bool checkScalar(const BIGNUM *scalar, std::string &error) {
  ECGroup group(EC_GROUP_new_by_curve_name(NID_X9_62_prime256v1));

  if (!group)
    return fail("cannot check the private key", error);

  if (BN_is_zero(scalar) ||
      BN_cmp(scalar, EC_GROUP_get0_order(group.get())) >= 0) {
    error = "the private key is out of range";
    return false;
  }

  return true;
}

bool makeECPrivateKey(const ECPrivateKey &ec, PKey &key, std::string &error) {
  BigNum scalar = toBigNum(ec.scalar);

  if (!scalar)
    return fail("cannot import the EC key", error);

  if (!checkScalar(scalar.get(), error))
    return false;

  ParamBuilder builder(OSSL_PARAM_BLD_new());
  std::vector<BigNum> owned;

  if (!builder ||
      !OSSL_PARAM_BLD_push_utf8_string(builder.get(),
                                       OSSL_PKEY_PARAM_GROUP_NAME,
                                       CurveNameP256, 0) ||
      !pushBigNum(builder.get(), OSSL_PKEY_PARAM_PRIV_KEY, ec.scalar, owned))
    return fail("cannot import the EC key", error);

  return makeKey("EC", builder.get(), EVP_PKEY_KEYPAIR, key, error);
}

bool makeECPublicKey(const ECPublicKey &ec, PKey &key, std::string &error) {
  Bytes point;

  if (!encodePoint(ec, point, error))
    return false;

  ParamBuilder builder(OSSL_PARAM_BLD_new());

  if (!builder ||
      !OSSL_PARAM_BLD_push_utf8_string(builder.get(),
                                       OSSL_PKEY_PARAM_GROUP_NAME,
                                       CurveNameP256, 0) ||
      !OSSL_PARAM_BLD_push_octet_string(builder.get(),
                                        OSSL_PKEY_PARAM_PUB_KEY, point.data(),
                                        point.size()))
    return fail("cannot import the EC key", error);

  return makeKey("EC", builder.get(), EVP_PKEY_PUBLIC_KEY, key, error);
}

// Signs the digest with EVP_PKEY_sign(); for RSA with PKCS#1 v1.5 padding,
// for EC with the nonce of RFC 6979 if OpenSSL has it.
bool signDigest(EVP_PKEY *key, bool rsa, HashAlgorithm algorithm,
                const uint8_t *digest, size_t digestSize, Bytes &signature,
                std::string &error) {
  PKeyContext context(EVP_PKEY_CTX_new_from_pkey(nullptr, key, nullptr));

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
  PKeyContext context(EVP_PKEY_CTX_new_from_pkey(nullptr, key, nullptr));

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

  // The digests are built into OpenSSL; they fail only without memory.
  static void check(int ok) {
    if (!ok)
      throw std::bad_alloc();
  }

  HashAlgorithm algorithm;
  DigestContext context;
};

class OpenSSLBackend : public Backend {
public:
  const char *getName() const override { return "openssl"; }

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

    return checkDigest(algorithm, digestSize, error) &&
           makeRSAPrivateKey(rsa, key, error) &&
           signDigest(key.get(), /*rsa=*/true, algorithm, digest, digestSize,
                      signature, error);
  }

  bool verifyRSA(const RSAPublicKey &rsa, HashAlgorithm algorithm,
                 const uint8_t *digest, size_t digestSize,
                 const Bytes &signature, std::string &error) const override {
    PKey key;

    return checkDigest(algorithm, digestSize, error) &&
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

    ECGroup group(EC_GROUP_new_by_curve_name(NID_X9_62_prime256v1));
    BigNumContext context(BN_CTX_new());
    BigNum scalar = toBigNum(ec.scalar);
    BigNum x(BN_new());
    BigNum y(BN_new());

    if (!group || !context || !scalar || !x || !y)
      return fail("cannot derive the public key", error);

    if (!checkScalar(scalar.get(), error))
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

    if (cipher == RC2)
      loadLegacyProvider();

    Cipher implementation(EVP_CIPHER_fetch(nullptr, name, nullptr));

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

  bool decodePKCS12(const Bytes &file, const std::string &password,
                    PKCS12Contents &contents,
                    std::string &error) const override {
    loadLegacyProvider();

    const unsigned char *p = file.data();
    PKCS12File p12(d2i_PKCS12(nullptr, &p, static_cast<long>(file.size())));

    if (!p12)
      return fail("cannot read the PKCS#12 file", error);

    EVP_PKEY *keyResult = nullptr;
    X509 *certificateResult = nullptr;
    STACK_OF(X509) *chainResult = nullptr;

    // An empty password is encoded either as no password or as an empty
    // string, depending on the program that wrote the file.
    if (!PKCS12_parse(p12.get(), password.c_str(), &keyResult,
                      &certificateResult, &chainResult) &&
        !(password.empty() &&
          PKCS12_parse(p12.get(), nullptr, &keyResult, &certificateResult,
                       &chainResult)))
      return fail("cannot decrypt the PKCS#12 file (wrong password?)", error);

    ERR_clear_error();
    PKey key(keyResult);
    Certificate certificate(certificateResult);
    CertificateStack chain(chainResult);
    PKCS12Contents result;

    if (key) {
      PrivateKeyInfo info(EVP_PKEY2PKCS8(key.get()));

      if (!info || !encode(info.get(), i2d_PKCS8_PRIV_KEY_INFO,
                           result.privateKeyInfo))
        return fail("cannot encode the private key", error);
    }

    if (certificate) {
      result.certificates.push_back(Bytes());

      if (!encode(certificate.get(), i2d_X509, result.certificates.back()))
        return fail("cannot encode a certificate", error);
    }

    for (int i = 0; chain && i < sk_X509_num(chain.get()); ++i) {
      result.certificates.push_back(Bytes());

      if (!encode(sk_X509_value(chain.get(), i), i2d_X509,
                  result.certificates.back()))
        return fail("cannot encode a certificate", error);
    }

    contents = result;
    return true;
  }

private:
  static bool isOnCurve(const ECPublicKey &ec) {
    ECGroup group(EC_GROUP_new_by_curve_name(NID_X9_62_prime256v1));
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

  template <typename T>
  static bool encode(const T *object,
                     int (*i2d)(const T *, unsigned char **), Bytes &der) {
    unsigned char *buffer = nullptr;
    const int size = i2d(object, &buffer);

    if (size <= 0)
      return false;

    der.assign(buffer, buffer + size);
    OPENSSL_free(buffer);
    return true;
  }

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
};

} // unnamed namespace

const Backend &getBackend() {
  static const OpenSSLBackend Instance;
  return Instance;
}

} // namespace openssl
} // namespace crypto
