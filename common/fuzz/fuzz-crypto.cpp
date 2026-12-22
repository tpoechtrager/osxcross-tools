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

// libFuzzer target for the operations of the crypto backends that get
// untrusted input: the verification of RSA and ECDSA signatures (keys and
// signatures from certificates, CMS signatures and XAR archives), CBC
// decryption (PKCS#12 files) and the hashes (see fuzz.cpp for the other
// targets). Each input runs on every backend that is compiled in (OpenSSL
// and builtin by default), and the results are compared. Errors in the input
// are fine; crashes, hangs, sanitizer reports and the differences below are
// not.
//
// The first byte selects the operation (modulo 4), the second the hash or
// the cipher. The rest, by operation:
//
//   0 RSA:   u16 size of the modulus (big-endian), modulus, u8 size of the
//            exponent, exponent, digest, signature (the remaining bytes)
//   1 ECDSA: x (32 bytes), y (32), digest, signature (the remaining bytes)
//   2 CBC:   u8 size of the key, key, iv (one block), input (the remaining
//            bytes, cut to whole blocks)
//   3 hash:  the data, hashed whole and in pieces of the size of byte 1
//
// The digest has the size of the hash. What is compared:
//
//  - RSA: the result, for keys that every backend must support (a modulus
//    of 1024 to 8192 bits that is odd, and the exponent 3 or 65537); for
//    others the backends may differ in what they accept;
//  - ECDSA: the result;
//  - CBC: the output, where all backends succeed (OpenSSL 3 needs the
//    legacy provider for RC2 and refuses it without);
//  - hash: the digests, and the same digest in pieces.

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "common/crypto/crypto.h"

namespace {

// Takes fields from the front of the input.
class Fields {
public:
  Fields(const uint8_t *data, size_t size) : data(data), size(size) {}

  bool take(size_t count, crypto::Bytes &out) {
    if (count > size)
      return false;

    out.assign(data, data + count);
    data += count;
    size -= count;
    return true;
  }

  bool byte(size_t &value) {
    crypto::Bytes one;

    if (!take(1, one))
      return false;

    value = one[0];
    return true;
  }

  crypto::Bytes rest() {
    crypto::Bytes out(data, data + size);
    size = 0;
    return out;
  }

private:
  const uint8_t *data;
  size_t size;
};

const crypto::HashAlgorithm Hashes[] = {crypto::SHA1, crypto::SHA256,
                                        crypto::SHA384};

// The size in bits of a big-endian number.
size_t bitLength(const crypto::Bytes &number) {
  for (size_t i = 0; i < number.size(); i++) {
    if (number[i] != 0) {
      size_t bits = (number.size() - i) * 8;

      for (uint8_t top = number[i]; (top & 0x80) == 0; top <<= 1)
        bits--;

      return bits;
    }
  }

  return 0;
}

bool isExponent(const crypto::Bytes &exponent, uint32_t value) {
  size_t i = 0;

  while (i < exponent.size() && exponent[i] == 0)
    i++;

  uint64_t number = 0;

  for (; i < exponent.size(); i++) {
    if (number > 0xffffffffu)
      return false;

    number = number << 8 | exponent[i];
  }

  return number == value;
}

void checkRSA(const std::vector<const crypto::Backend *> &backends,
              crypto::HashAlgorithm algorithm, Fields &fields) {
  crypto::Bytes sizeBytes, digest;
  crypto::RSAPublicKey key;
  size_t exponentSize = 0;

  if (!fields.take(2, sizeBytes) ||
      !fields.take(size_t(sizeBytes[0]) << 8 | sizeBytes[1], key.modulus) ||
      !fields.byte(exponentSize) ||
      !fields.take(exponentSize, key.publicExponent) ||
      !fields.take(crypto::getDigestSize(algorithm), digest))
    return;

  const crypto::Bytes signature = fields.rest();
  const size_t bits = bitLength(key.modulus);
  const bool supported = bits >= 1024 && bits <= 8192 &&
                         (key.modulus.back() & 1) != 0 &&
                         (isExponent(key.publicExponent, 3) ||
                          isExponent(key.publicExponent, 65537));
  int first = -1;

  for (const crypto::Backend *backend : backends) {
    std::string error;
    const bool ok = backend->verifyRSA(key, algorithm, digest.data(),
                                       digest.size(), signature, error);

    if (!ok && error.empty())
      __builtin_trap();

    if (supported && first != -1 && first != int(ok))
      __builtin_trap();

    first = ok;
  }
}

void checkECDSA(const std::vector<const crypto::Backend *> &backends,
                crypto::HashAlgorithm algorithm, Fields &fields) {
  crypto::ECPublicKey key;
  crypto::Bytes digest;
  key.curve = crypto::P256;

  if (!fields.take(32, key.x) || !fields.take(32, key.y) ||
      !fields.take(crypto::getDigestSize(algorithm), digest))
    return;

  const crypto::Bytes signature = fields.rest();
  int first = -1;

  for (const crypto::Backend *backend : backends) {
    std::string error;
    const bool ok = backend->verifyECDSA(key, algorithm, digest.data(),
                                         digest.size(), signature, error);

    if ((!ok && error.empty()) || (first != -1 && first != int(ok)))
      __builtin_trap();

    first = ok;
  }
}

void checkCBC(const std::vector<const crypto::Backend *> &backends,
              size_t selector, Fields &fields) {
  const crypto::BlockCipher cipher =
      selector % 3 == 0 ? crypto::AES
                        : selector % 3 == 1 ? crypto::TRIPLE_DES : crypto::RC2;
  const size_t block = crypto::getBlockSize(cipher);
  size_t keySize = 0;
  crypto::Bytes key, iv;

  if (!fields.byte(keySize) || !fields.take(keySize, key) ||
      !fields.take(block, iv))
    return;

  crypto::Bytes input = fields.rest();
  input.resize(input.size() / block * block);
  bool haveFirst = false;
  crypto::Bytes first;

  for (const crypto::Backend *backend : backends) {
    std::string error;
    crypto::Bytes output;

    if (!backend->decryptCBC(cipher, key, iv, input, output, error)) {
      if (error.empty())
        __builtin_trap();

      continue;
    }

    if (output.size() != input.size() || (haveFirst && output != first))
      __builtin_trap();

    first = output;
    haveFirst = true;
  }
}

void checkHash(const std::vector<const crypto::Backend *> &backends,
               size_t selector, Fields &fields) {
  const crypto::Bytes data = fields.rest();
  const size_t piece = 1 + selector;

  for (crypto::HashAlgorithm algorithm : Hashes) {
    crypto::Bytes first;

    for (const crypto::Backend *backend : backends) {
      std::unique_ptr<crypto::Hasher> hasher =
          backend->createHasher(algorithm);
      crypto::Bytes whole(crypto::getDigestSize(algorithm));
      crypto::Bytes pieces(whole.size());
      hasher->update(data.data(), data.size());
      hasher->finish(whole.data());

      // finish() resets the hasher for the next message.
      for (size_t at = 0; at < data.size(); at += piece)
        hasher->update(data.data() + at, std::min(piece, data.size() - at));

      hasher->finish(pieces.data());

      if (pieces != whole || (!first.empty() && whole != first))
        __builtin_trap();

      first = whole;
    }
  }
}

} // unnamed namespace

// NOLINTNEXTLINE(readability-identifier-naming)
extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
  if (size < 2)
    return 0;

  static const std::vector<const crypto::Backend *> Backends =
      crypto::getBackends();
  const size_t operation = data[0] % 4;
  const size_t selector = data[1];
  const crypto::HashAlgorithm algorithm = Hashes[selector % 3];
  Fields fields(data + 2, size - 2);

  switch (operation) {
  case 0:
    checkRSA(Backends, algorithm, fields);
    break;
  case 1:
    checkECDSA(Backends, algorithm, fields);
    break;
  case 2:
    checkCBC(Backends, selector, fields);
    break;
  default:
    checkHash(Backends, selector, fields);
    break;
  }

  return 0;
}
