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

// Built and run by openssl-probe.sh, not part of the tools. It is linked with
// the OpenSSL backend and the flags that the build would use, and checks that
// the backend works with the installed library: the version of the headers,
// known answers for the hashes, an RSA signature and the block ciphers of
// PKCS#12, and an ECDSA round trip. It prints the version of the library and
// exits with 0, or prints the check that failed and exits with 1.
//
// The expected values come from the openssl command line tool (genpkey,
// pkeyutl, enc), not from the tools.

#include "common/crypto/crypto.h"

#include <cstdio>
#include <string>

namespace {

using crypto::Bytes;

// SHA-1 and SHA-256 of "abc" (FIPS 180-4 examples).
const char *const Sha1Abc = "a9993e364706816aba3e25717850c26c9cd0d89d";
const char *const Sha256Abc =
    "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad";

// A 2048 bit RSA key and its PKCS#1 v1.5 signature of the SHA-256 digest
// of "abc".
const char *const RsaModulus =
    "e6b8823edd7f26b984aeefd402c3b7231699b956938ec5a4bff21a145eea8bc3"
    "a3a027dfa86effc2ccf4206b76e6eac0cc694c2d8ee5fee729f4b2fd0787756f"
    "5152b50a938a5c75737b651367fda261b4938fecb8b94f36211391d849f2862d"
    "6a903f1159bfc3de16f1ed40e7d1d5e825806806fb69f04415ff4b6e8af19566"
    "05a7e70eb385c9726e09e24e759db129f1891d83bf97988c40abf59351e77291"
    "de7b3d574890e3091a1b67317f789a259465b383b6e86005ec0137ebd711127b"
    "f18a5eea34c4563cf7f897916d8b29c30610fd30a1c5b87ca97659cf6986b32b"
    "2fe5f03696c3765bb0270ce41d8c116903fd30bcd799fed3b19aa58c86191789";

const char *const RsaPrivateExponent =
    "28cb1bc048c27812da2a621e1ec50306f1b2896a0cd9f4091ea50c4668c7d8a1"
    "653766856d8efeaaaf3944d82b6445c28401e425b3fbe77770dc229f896ac271"
    "45b4356d62cbd6702fd473f91bec64ff1881f4b31ab02d18b97d6fce89b8974f"
    "c5652eb97f20605dceb9c4c4b2984fd56578102c97dc51ce80032d0fa50274f3"
    "0873814cc29cbc4dfa46ad4834d416092145e7c24191182e1ebb01370390a79f"
    "27c40eea4c633ab100a16ae70ca9397649e67ad3407fd963c4fbab45c23a1325"
    "69b06edd0c58468a0b352d40b93b4de029464d1f6e64910ee1a570c830680280"
    "a60d7c76cf18f93f78135a53d6df45aa58d7ea6d4b06daf372adc40fe3ca5047";

const char *const RsaPrime1 =
    "fbacb4104533beae58b23dcdbd75543f11705d693fda38ec96e6321314e9bcf9"
    "0160e0f73c3368753bd0a0731a9d333bbbda93663598ac36d6bddc30aa017bd0"
    "e5fb1c4e5d87f9461ba3e35661cd12a5eaf51e51bd42330b22427351f3567be5"
    "6f49c1782f6e15208c435c9f7ce49f5900b0de3837317d6b882def828a3d73df";

const char *const RsaPrime2 =
    "eaaf9d411636efa19dea9d0c906dabc5da2453893b580479a78f7ba1fa90be62"
    "1922a715c6d9818276917bc89f1c1098c1e476b113e233b66006c3645ccbc710"
    "08ec45046c607f99452da51697d7dec44fcd0bbc67ccd37f95ee76dfe17d1150"
    "474336f1d865e89b122720fe00ebbe99af0d76618e2ad855d26b28c63d562197";

const char *const RsaExponent1 =
    "1e70f24ab18423c144db325c8b5900baac2a523223d60a629b91f6669675fb34"
    "873527a0dff83bdf4a3fded86d54ac58c24d1add17088374129f5e5dc8826b6e"
    "8612cc86b20b7b5c3e85a13ed68f8e7ce1218aec4a1f12bb7b065c9a81fb68fb"
    "046e0067c01ce9934943f0951def2d52ffa1650f99a573cd28e89d7ac5abcf33";

const char *const RsaExponent2 =
    "3247c7c03f1b2c020b4c4db3786a16c83ff152786f5f6f2e0549476aafbd3d1c"
    "d557c8467120fe8f4e09e3645b3a6f0fdb52b05f45ec4bba021ed0d3fad1a9e7"
    "7491f2437d58bb5dc225825e31d00d293013b534fb6435d7faee6947940ef09b"
    "ab78ea17ac8e40e4a06203be87c1fa4700eb3876b437d7bba36654090cf11c27";

const char *const RsaCoefficient =
    "039269fd787851fe7366471421bd3e286a615b12d1161ddee052093ba97378a5"
    "71433fd7de22517cefe2a7ccdb4750038cfb9e967dd9bbc53c5de9e5a9a74240"
    "a7ad1c167056aa97aa77899af8fd72dbec225f99d363d13b084ae766448097f7"
    "86d24de42af29fcc091b7367c8cb3a9bc38cec2391d6459e133974e01d191361";

const char *const RsaSignature =
    "7085de4ec9aa24391fe7e891402e77f1b53ba1003a724928a8788da1b1b7276b"
    "5714e23b4619b8b1be0e2dd2ad3596178d8dac0ce83ea7739814c0aab1b4e610"
    "65beacc02ffc819c0cead8156e85342c44caa5f779335e9f28950270f15236f8"
    "678bf31187fb13270c271627c8325aa25dafd31341284dde4ed553445a57bc04"
    "a549dd298cdcbcea1585e7f71ec7fe4fc86344471f502ab11b5a1bddfc980681"
    "2ded193f4a8a3b6591edf3c99b8270b1fcbc464ad56647e524b4278da14f1b76"
    "22e0c8a2de48fb0dd504995559154ec759af03d71d2d0eefa248f44776918ea6"
    "6150972c007a7d53e3820b2539ca588479c9760cdb321291ad49b8c7a5f68f42";

// An ECDSA P-256 key.
const char *const EcScalar =
    "8c3e396864d3d369852953122579bcfe99fc2294a9ffc9e4b8143b396fbc6878";
const char *const EcX =
    "c37ee3bacde671964f593f433916a5c840604b3cbb8a11609fd8052e549e526d";
const char *const EcY =
    "8a0ec752de2cd3585556b6d6f515060f12325e334b2f39b9549bd4e5c19ba119";

// The plaintext of the cipher tests is the bytes 0 to 31, CBC without
// padding.
const char *const DesKey = "000102030405060708090a0b0c0d0e0f1011121314151617";
const char *const DesIv = "a0a1a2a3a4a5a6a7";
const char *const DesCipherText =
    "b46158af3dada04c3479a3ec7a222e0425ed80a5bb2df7a2f83e1f4872297a15";
const char *const AesKey =
    "404142434445464748494a4b4c4d4e4f505152535455565758595a5b5c5d5e5f";
const char *const AesIv = "b0b1b2b3b4b5b6b7b8b9babbbcbdbebf";
const char *const AesCipherText =
    "f17ba306405da7dad27076fdd738477496f416cd90e71bdf63972ea2aba469a4";
// RC2 with a 40 bit key, as in old PKCS#12 files.
const char *const Rc2Key = "1112131415";
const char *const Rc2CipherText =
    "93aa78e74b6a773e3b273dfdab9affdbd2b3c548cbe1f8f1a7de7e9f3ce9318b";

Bytes fromHex(const char *text) {
  Bytes bytes;
  unsigned int high = 0;
  bool haveHigh = false;

  for (; *text; ++text) {
    const char c = *text;
    const unsigned int digit =
        c >= 'a' ? static_cast<unsigned int>(c - 'a') + 10
                 : static_cast<unsigned int>(c - '0');

    if (haveHigh)
      bytes.push_back(static_cast<uint8_t>(high << 4 | digit));
    else
      high = digit;

    haveHigh = !haveHigh;
  }

  return bytes;
}

int fail(const char *check, const std::string &error) {
  std::printf("%s failed", check);

  if (!error.empty())
    std::printf(": %s", error.c_str());

  std::printf("\n");
  return 1;
}

int fail(const char *check) { return fail(check, std::string()); }

int checkHash(const crypto::Backend &backend, crypto::HashAlgorithm algorithm,
              const char *expected) {
  std::unique_ptr<crypto::Hasher> hasher = backend.createHasher(algorithm);

  if (!hasher)
    return fail(crypto::getHashAlgorithmName(algorithm));

  Bytes digest(crypto::getDigestSize(algorithm));
  hasher->update("abc", 3);
  hasher->finish(digest.data());
  return digest == fromHex(expected)
             ? 0
             : fail(crypto::getHashAlgorithmName(algorithm));
}

int checkRSA(const crypto::Backend &backend) {
  crypto::RSAPrivateKey key;
  key.modulus = fromHex(RsaModulus);
  key.publicExponent = fromHex("010001");
  key.privateExponent = fromHex(RsaPrivateExponent);
  key.prime1 = fromHex(RsaPrime1);
  key.prime2 = fromHex(RsaPrime2);
  key.exponent1 = fromHex(RsaExponent1);
  key.exponent2 = fromHex(RsaExponent2);
  key.coefficient = fromHex(RsaCoefficient);

  crypto::RSAPublicKey publicKey;
  publicKey.modulus = key.modulus;
  publicKey.publicExponent = key.publicExponent;

  const Bytes digest = fromHex(Sha256Abc);
  Bytes signature;
  std::string error;

  if (!backend.signRSA(key, crypto::SHA256, digest.data(), digest.size(),
                       signature, error))
    return fail("RSA signature", error);

  if (signature != fromHex(RsaSignature))
    return fail("RSA signature");

  if (!backend.verifyRSA(publicKey, crypto::SHA256, digest.data(),
                         digest.size(), signature, error))
    return fail("RSA verification", error);

  signature[0] ^= 1;

  if (backend.verifyRSA(publicKey, crypto::SHA256, digest.data(),
                        digest.size(), signature, error))
    return fail("RSA verification of a wrong signature");

  return 0;
}

// ECDSA is randomized in some versions of the libraries, so the signature
// is only verified.
int checkECDSA(const crypto::Backend &backend) {
  crypto::ECPrivateKey key;
  key.curve = crypto::P256;
  key.scalar = fromHex(EcScalar);

  crypto::ECPublicKey publicKey;
  std::string error;

  if (!backend.deriveECPublicKey(key, publicKey, error))
    return fail("EC public key", error);

  if (publicKey.x != fromHex(EcX) || publicKey.y != fromHex(EcY))
    return fail("EC public key");

  const Bytes digest = fromHex(Sha256Abc);
  Bytes signature;

  if (!backend.signECDSA(key, crypto::SHA256, digest.data(), digest.size(),
                         signature, error))
    return fail("ECDSA signature", error);

  if (!backend.verifyECDSA(publicKey, crypto::SHA256, digest.data(),
                           digest.size(), signature, error))
    return fail("ECDSA verification", error);

  signature[0] ^= 1;

  if (backend.verifyECDSA(publicKey, crypto::SHA256, digest.data(),
                          digest.size(), signature, error))
    return fail("ECDSA verification of a wrong signature");

  return 0;
}

int checkCipher(const crypto::Backend &backend, const char *name,
                crypto::BlockCipher cipher, const char *key, const char *iv,
                const char *cipherText) {
  Bytes plainText;
  std::string error;

  if (!backend.decryptCBC(cipher, fromHex(key), fromHex(iv),
                          fromHex(cipherText), plainText, error))
    return fail(name, error);

  Bytes expected;

  for (uint8_t i = 0; i < 32; ++i)
    expected.push_back(i);

  return plainText == expected ? 0 : fail(name);
}

} // unnamed namespace

int main() {
  const crypto::Backend &backend = crypto::openssl::getBackend();
  std::string error;

  if (!crypto::openssl::checkLibraryVersion(error)) {
    std::printf("%s\n", error.c_str());
    return 1;
  }

  int status = checkHash(backend, crypto::SHA1, Sha1Abc);

  if (!status)
    status = checkHash(backend, crypto::SHA256, Sha256Abc);

  if (!status)
    status = checkRSA(backend);

  if (!status)
    status = checkECDSA(backend);

  // The ciphers of PKCS#12. RC2 is in the legacy provider of OpenSSL 3, which
  // some systems do not install; the builtin backend has it.
  if (!status)
    status = checkCipher(backend, "3DES decryption", crypto::TRIPLE_DES,
                         DesKey, DesIv, DesCipherText);

  if (!status)
    status = checkCipher(backend, "AES decryption", crypto::AES, AesKey, AesIv,
                         AesCipherText);

  if (!status)
    status = checkCipher(backend, "RC2 decryption", crypto::RC2, Rc2Key, DesIv,
                         Rc2CipherText);

  if (!status)
    std::printf("%s\n", backend.getLibraryVersion().c_str());

  return status;
}
