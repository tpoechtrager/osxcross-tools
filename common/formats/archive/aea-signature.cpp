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

#include "common/formats/archive/aea-signature.h"

#include <algorithm>
#include <cstring>
#include <ctime>
#include <utility>

#include "common/crypto/crypto.h"
#include "common/crypto/kdf.h"
#include "common/crypto/trust/chain.h"
#include "common/crypto/x509/x509.h"
#include "common/formats/archive/apple-roots.h"
#include "common/formats/archive/xar-signature.h"

namespace archive {

namespace {

using util::Bytes;

const char ChainName[] = "com.apple.ias.signature.certificate-chain";
const size_t MacSize = 32;

// HKDF-SHA256 (RFC 5869), one block. The archive supplies a salt only
// for the main key. All keys in profile 0 are public. The signature
// authenticates the first MAC, which anchors the chain.
Bytes derive(const Bytes &key, Bytes info, const Bytes &salt = Bytes()) {
  const crypto::Backend &backend = crypto::getBackend();
  const Bytes prk = crypto::hmac(backend, crypto::SHA256, salt, key);
  info.push_back(1);
  return crypto::hmac(backend, crypto::SHA256, prk, info);
}

Bytes indexedKey(const Bytes &key, const char *label, uint32_t index) {
  Bytes info = util::toBytes(label);
  info.resize(info.size() + 4);
  util::writeLE32(info.data() + info.size() - 4, index);
  return derive(key, info);
}

Bytes headerMac(const Bytes &key, const uint8_t *header, size_t size,
                const Bytes &extra) {
  Bytes input = extra;
  input.insert(input.end(), header, header + size);
  input.resize(input.size() + 8);
  util::writeLE64(input.data() + input.size() - 8, extra.size());
  return crypto::hmac(crypto::getBackend(), crypto::SHA256, key, input);
}

// Accept only the single chain entry of the observed profile, in leaf,
// issuer, anchor order. The embedded anchor must match the pinned DER.
bool readChain(const Bytes &auth, const AeaTrust &trust,
               std::vector<x509::Certificate> &chain, std::string &error) {
  const size_t start = 4 + sizeof(ChainName);

  if (auth.size() <= start || util::readLE32(auth.data()) != auth.size() ||
      memcmp(auth.data() + 4, ChainName, sizeof(ChainName)) != 0)
    return false;

  std::vector<std::pair<std::string, Bytes>> blocks;

  if (!x509::parsePEM(std::string(auth.begin() + start, auth.end()), blocks,
                      error) ||
      blocks.size() != 3 || blocks[2].first != "CERTIFICATE" ||
      blocks[2].second != trust.root)
    return false;

  chain.resize(2);

  for (size_t i = 0; i < chain.size(); ++i) {
    if (blocks[i].first != "CERTIFICATE" ||
        !x509::parseCertificate(blocks[i].second, chain[i], error))
      return false;
  }

  return true;
}

bool checkSigner(const Bytes &auth, const AeaTrust &trust,
                 crypto::ECPublicKey &key, std::string &description,
                 std::string &error) {
  std::vector<x509::Certificate> chain, path;

  if (!readChain(auth, trust, chain, error)) {
    error = "invalid AEA certificate chain";
    return false;
  }

  const x509::Certificate &leaf = chain.front();
  auto uid = leaf.subject.find("UID");

  if (leaf.keyType != x509::EC_KEY || leaf.ecKey.curve != crypto::P256 ||
      !leaf.hasKeyUsage || leaf.extensions.count("2.5.29.37") ||
      uid == leaf.subject.end() ||
      uid->second != "identity:idms.group.13554492") {
    error = "unexpected AEA signing certificate";
    return false;
  }

  trust::Policy policy;
  policy.allowExpired = true;
  policy.time = trust.time;
  policy.intermediateFingerprints.push_back(trust.intermediate);
  policy.signerExtensions.push_back("1.2.840.113635.100.19.1.1.1.5");

  if (!trust::verifyChain(leaf, chain, {trust.root}, policy, path, error))
    return false;

  if (path.size() != 3) {
    error = "missing AEA intermediate certificate";
    return false;
  }

  key = leaf.ecKey;
  XarSignatureResult result;
  result.now = trust.time;
  result.signerNotAfter = leaf.notAfter;
  result.issuer = path[1].commonName;
  result.issuerNotAfter = path[1].notAfter;
  description = describeAppleSignature(result, /*verdict=*/true);
  return true;
}

} // unnamed namespace

AeaTrust getAppleAeaTrust() {
  AeaTrust trust;
  trust.time = std::time(nullptr);

  for (const AppleRootCertificate &root : getAppleRootCertificates()) {
    if (root.fileName == "AppleRootCA-G3.cer")
      trust.root = root.der;
  }

  // Apple Platform Signing ECC CA 1 - G1.
  trust.intermediate =
      "96039909bc312a54224f43f5b17428bf346bf2ba0ecd9aa8138eaaca1f1941f4";
  return trust;
}

bool AeaVerifier::begin(const Source &source, const uint8_t *prefix,
                        const uint8_t *root, const AeaTrust &trust,
                        std::string &description, std::string &error) {
  Bytes auth(util::readLE32(prefix + 8));
  Bytes padded(128), keys(96);
  nextMac.resize(MacSize);
  const uint64_t at = 12 + auth.size();

  if ((!auth.empty() && !source.read(12, auth.data(), auth.size(), error)) ||
      !source.read(at, padded.data(), padded.size(), error) ||
      !source.read(at + 128, keys.data(), keys.size(), error) ||
      !source.read(at + 128 + 96 + 48, nextMac.data(), MacSize, error))
    return false;

  crypto::ECPublicKey key;

  if (!checkSigner(auth, trust, key, description, error))
    return false;

  // A P-256 signature always has a short DER length.
  const size_t length = 2 + padded[1];
  Bytes signature;

  if (length > padded.size() ||
      std::any_of(padded.begin() + length, padded.end(),
                  [](uint8_t b) { return b != 0; }) ||
      !x509::decodeECDSASignature(
          Bytes(padded.begin(), padded.begin() + length),
          key.curve, signature)) {
    error = "invalid AEA signature or padding";
    return false;
  }

  Bytes data(prefix, prefix + 12);
  util::append(data, auth);
  data.resize(data.size() + 128);
  util::append(data, keys);
  data.insert(data.end(), root, root + 48);
  util::append(data, nextMac);
  const Bytes digest = crypto::hash(crypto::SHA256, data);

  if (!crypto::getBackend().verifyECDSA(key, crypto::SHA256, digest.data(),
                                         digest.size(), signature, error))
    return false;

  Bytes info = util::toBytes("AEA_AMK");
  info.insert(info.end(), prefix + 4, prefix + 8);
  info.push_back(4); // uncompressed X9.63 point
  util::append(info, key.x);
  util::append(info, key.y);
  mainKey = derive(Bytes(keys.begin(), keys.begin() + 32), info,
                   Bytes(keys.begin() + 32, keys.begin() + 64));
  Bytes extra = nextMac;
  util::append(extra, auth);

  if (headerMac(derive(mainKey, util::toBytes("AEA_RHEK")), root, 48, extra) !=
      Bytes(keys.begin() + 64, keys.end())) {
    error = "wrong AEA root header MAC";
    return false;
  }

  return true;
}

bool AeaVerifier::cluster(const Source &source, uint64_t offset,
                          const Bytes &table, size_t slots,
                          std::string &error) {
  if (index > UINT32_MAX) {
    error = "too many AEA clusters";
    return false;
  }

  macs.resize((slots + 1) * MacSize);

  if (!source.read(offset, macs.data(), macs.size(), error))
    return false;

  clusterKey = indexedKey(mainKey, "AEA_CK", static_cast<uint32_t>(index++));
  const Bytes key = derive(clusterKey, util::toBytes("AEA_CHEK"));

  if (headerMac(key, table.data(), table.size(), macs) != nextMac) {
    error = "wrong AEA cluster header MAC";
    return false;
  }

  nextMac.assign(macs.begin(), macs.begin() + MacSize);
  return true;
}

void AeaVerifier::setMac(uint32_t slot, AeaSegment &segment) const {
  segment.macKey = indexedKey(clusterKey, "AEA_SK", slot);
  auto start = macs.begin() + (slot + 1) * MacSize;
  segment.mac.assign(start, start + MacSize);
}

bool checkAeaMac(const AeaSegment &segment, const uint8_t *stored) {
  if (segment.mac.empty())
    return true;

  const uint8_t extraLength[8] = {};
  return crypto::hmac(crypto::getBackend(), crypto::SHA256, segment.macKey,
                      stored, static_cast<size_t>(segment.storedSize),
                      extraLength, sizeof(extraLength)) == segment.mac;
}

} // namespace archive
