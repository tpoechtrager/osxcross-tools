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

#ifndef OSXCROSS_COMMON_CRYPTO_CRYPTO_H
#define OSXCROSS_COMMON_CRYPTO_CRYPTO_H

/*
 * The cryptographic primitives that codesign needs: hashes, RSA and ECDSA
 * signatures over a precomputed digest, and the block ciphers of PKCS#12
 * files.
 *
 * Everything else (DER, X.509, CMS, PEM, key files, the code signature
 * format) is implemented outside of common/crypto/ and only calls this
 * interface. Keys therefore cross it as raw integers.
 *
 * A backend implements the abstract class Backend. The backends that are
 * compiled in are chosen by the Makefile; common/crypto/crypto.cpp is the
 * only place that knows them by name. No code outside common/crypto/ uses
 * #ifdef for a backend.
 */

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace crypto {

typedef std::vector<uint8_t> Bytes;

/*
 * Hashes
 */

enum HashAlgorithm {
  SHA1,
  SHA256,
  SHA384,
  SHA512,
  UNKNOWN_HASH_ALGORITHM
};

// 20, 32, 48 or 64; 0 for UNKNOWN_HASH_ALGORITHM.
size_t getDigestSize(HashAlgorithm algorithm);

// "sha1", "sha256", "sha384", "sha512" or "unknown".
const char *getHashAlgorithmName(HashAlgorithm algorithm);

// The size of the blocks that the hash compresses, for HMAC: 64 for SHA1
// and SHA256, 128 for SHA384 and SHA512, 0 for UNKNOWN_HASH_ALGORITHM.
size_t getHashBlockSize(HashAlgorithm algorithm);

// Incremental hash. A Hasher is used by one thread at a time; separate
// Hashers of the same backend may run in parallel.
class Hasher {
public:
  virtual ~Hasher() {}
  virtual HashAlgorithm getAlgorithm() const = 0;

  // Appends 'size' bytes. 'data' may be null if 'size' is 0.
  virtual void update(const void *data, size_t size) = 0;

  // Writes getDigestSize(getAlgorithm()) bytes to 'digest' and resets the
  // Hasher to its initial state, so that it can hash the next message.
  virtual void finish(uint8_t *digest) = 0;
};

/*
 * Keys
 *
 * All integers are unsigned and big-endian. Leading zero bytes are
 * allowed in input and must be accepted by every backend.
 */

struct RSAPublicKey {
  Bytes modulus;         // n
  Bytes publicExponent;  // e
};

// The checks of RSA public keys that all backends share, made before the
// key is used: an odd modulus of 1024 to 8192 bits; an odd exponent e with
// 3 <= e < n (RFC 8017, 3.1), of at most 64 bits if the modulus has more
// than 3072 bits, as OpenSSL requires. A longer exponent makes one
// verification take seconds, and with e = 1 every padded message is its
// own signature.
bool checkRSAPublicKey(const RSAPublicKey &key, std::string &error);

// The fields of RSAPrivateKey in RFC 8017, A.1.2, without otherPrimeInfos
// (two-prime keys only).
struct RSAPrivateKey {
  Bytes modulus;          // n
  Bytes publicExponent;   // e
  Bytes privateExponent;  // d
  Bytes prime1;           // p
  Bytes prime2;           // q
  Bytes exponent1;        // d mod (p - 1)
  Bytes exponent2;        // d mod (q - 1)
  Bytes coefficient;      // q^-1 mod p
};

enum Curve {
  P256,  // NIST P-256, secp256r1, prime256v1
  P384,  // NIST P-384, secp384r1
  UNKNOWN_CURVE
};

// 32 for P256, 48 for P384, 0 for UNKNOWN_CURVE.
size_t getCurveFieldSize(Curve curve);

// An affine point that is not the point at infinity. 'x' and 'y' have
// exactly getCurveFieldSize(curve) bytes when a backend returns them.
struct ECPublicKey {
  Curve curve;
  Bytes x;
  Bytes y;
  ECPublicKey() : curve(UNKNOWN_CURVE) {}
};

// 'scalar' is the private value d, 1 <= d < order of the curve.
struct ECPrivateKey {
  Curve curve;
  Bytes scalar;
  ECPrivateKey() : curve(UNKNOWN_CURVE) {}
};

/*
 * Block ciphers
 *
 * Only decryption, for the private keys and certificates in PKCS#12 files.
 */

enum BlockCipher {
  AES,         // FIPS 197; keys of 16, 24 or 32 bytes
  TRIPLE_DES,  // TDEA (NIST SP 800-67) with three keys: 24 bytes
  RC2,         // RFC 2268 with 1 to 128 bytes of key; the effective key
               // length is the length of the key, as in PKCS#12
  UNKNOWN_BLOCK_CIPHER
};

// 16 for AES, 8 for TRIPLE_DES and RC2, 0 for UNKNOWN_BLOCK_CIPHER.
size_t getBlockSize(BlockCipher cipher);

/*
 * Backends
 *
 * Every method that can fail returns false and sets 'error' to a message
 * that can be shown to the user as is (no trailing period or newline,
 * starting with a lower case letter). On success, 'error' is not changed.
 *
 * 'digest' is always the hash of the signed data computed with
 * 'algorithm'; 'digestSize' must be getDigestSize(algorithm), otherwise the
 * method fails. Every method accepts SHA1, SHA256, SHA384
 * and SHA512.
 *
 * A Backend has no mutable state; its const methods may be called from
 * several threads at once.
 */

class Backend {
public:
  virtual ~Backend() {}

  // "openssl" or "builtin".
  virtual const char *getName() const = 0;

  // The library that the program runs with, as it names itself, such as
  // "OpenSSL 3.0.0 7 sep 2021" or "LibreSSL 3.4.1"; empty for the builtin
  // backend.
  virtual std::string getLibraryVersion() const { return std::string(); }

  // Never returns null for the four algorithms; returns null for
  // UNKNOWN_HASH_ALGORITHM.
  virtual std::unique_ptr<Hasher> createHasher(
      HashAlgorithm algorithm) const = 0;

  // RSASSA-PKCS1-v1_5 (RFC 8017, 8.2.1) with the DigestInfo of 'algorithm'.
  // The signature has exactly as many bytes as the modulus without leading
  // zeros. Must support moduli of 2048 to 4096 bits; may support others.
  // Uses the CRT values; the result is the same as with 'privateExponent'
  // alone.
  virtual bool signRSA(const RSAPrivateKey &key, HashAlgorithm algorithm,
                       const uint8_t *digest, size_t digestSize,
                       Bytes &signature, std::string &error) const = 0;

  // RSASSA-PKCS1-v1_5 verification (RFC 8017, 8.2.2). Returns false with
  // an error for an invalid signature, too. Must support moduli of 1024 to
  // 8192 bits.
  virtual bool verifyRSA(const RSAPublicKey &key, HashAlgorithm algorithm,
                         const uint8_t *digest, size_t digestSize,
                         const Bytes &signature,
                         std::string &error) const = 0;

  // ECDSA (FIPS 186-5) with the deterministic nonce of RFC 6979, section
  // 3.2, where the HMAC uses 'algorithm'. The digest is converted to an
  // integer as in RFC 6979, 2.4 (bits2int). 'signature' is r || s, each
  // exactly getCurveFieldSize() bytes; the DER encoding (Ecdsa-Sig-Value)
  // is done outside of the backend.
  virtual bool signECDSA(const ECPrivateKey &key, HashAlgorithm algorithm,
                         const uint8_t *digest, size_t digestSize,
                         Bytes &signature, std::string &error) const = 0;

  // ECDSA verification. 'signature' is r || s as returned by signECDSA().
  // Returns false with an error for an invalid signature or a public key
  // that is not on the curve.
  virtual bool verifyECDSA(const ECPublicKey &key, HashAlgorithm algorithm,
                           const uint8_t *digest, size_t digestSize,
                           const Bytes &signature,
                           std::string &error) const = 0;

  // Computes the public point d * G, to match a key with a certificate.
  virtual bool deriveECPublicKey(const ECPrivateKey &key,
                                 ECPublicKey &publicKey,
                                 std::string &error) const = 0;

  // Decrypts 'input' in CBC mode (NIST SP 800-38A) with 'key' and the
  // initialization vector 'iv' of getBlockSize(cipher) bytes. The size of
  // 'input' must be a multiple of the block size. Padding is part of the
  // output: the caller removes it.
  virtual bool decryptCBC(BlockCipher cipher, const Bytes &key,
                          const Bytes &iv, const Bytes &input, Bytes &output,
                          std::string &error) const = 0;
};

// The backends that are compiled in, the default backend first. Never
// empty.
std::vector<const Backend *> getBackends();

// The backend named by 'name', or null if it is not compiled in.
const Backend *findBackend(const std::string &name);

// The backend that codesign uses: the one named by the environment
// variable OSXCROSS_TOOLS_CRYPTO if it is set, otherwise the default
// backend chosen at build time (OpenSSL if available). Exits with an error
// message if the variable names a backend that is not compiled in.
const Backend &getBackend();

// Called by a backend when its library fails where another backend may
// not, such as OpenSSL without the provider of an algorithm; not for
// invalid input or a signature that does not match. Thread-safe.
void reportLibraryError();

// After reportLibraryError(), the note that the builtin backend can be
// used instead, if it is compiled in; otherwise empty. The program prints
// it once after a failure.
std::string getLibraryErrorNote();

// The name in front of the messages of exitWithLibraryError() and of an
// unknown OSXCROSS_TOOLS_CRYPTO (default: "osxcross-tools"). The program sets
// it once at the start.
void setProgramName(const std::string &name);

// Prints "<program>: <error>" and the note of getLibraryErrorNote() and
// exits with 1; for a library error where the interface has no way to
// return one (Hasher).
[[noreturn]] void exitWithLibraryError(const std::string &error);

/*
 * Helpers on top of getBackend()
 */

Bytes hash(HashAlgorithm algorithm, const void *data, size_t size);
Bytes hash(HashAlgorithm algorithm, const Bytes &data);

/*
 * Entry points of the backends, used only by common/crypto/crypto.cpp. Each
 * is defined only if its backend is compiled in.
 */

namespace openssl {
const Backend &getBackend();

// Whether the library is one that the headers of the build belong to: the same
// LibreSSL, or an OpenSSL of the same major version. For probe.cpp.
bool checkLibraryVersion(std::string &error);
} // namespace openssl

namespace builtin {
const Backend &getBackend();
} // namespace builtin

} // namespace crypto

#endif // OSXCROSS_COMMON_CRYPTO_CRYPTO_H
