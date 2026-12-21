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

#include "common/formats/archive/xar-signature.h"

#include <cstring>
#include <memory>

#include "common/base/util/text.h"
#include "common/crypto/cms/cms.h"
#include "common/crypto/crypto.h"
#include "common/crypto/der/der.h"
#include "common/crypto/x509/x509.h"
#include "common/formats/archive/apple-roots.h"

namespace archive {

namespace {

const char *const OIDSoftwareUpdateSigning = "1.2.840.113635.100.4.1";
const char *const OIDSoftwareUpdateSigner = "1.2.840.113635.100.6.1.29.2";
const char *const OIDSoftwareUpdateCA = "1.2.840.113635.100.6.2.19";

// The largest RSA signature (8192 bits) and the piece of member data that
// is hashed at a time.
const uint64_t MaxSignatureSize = 1024;
// The slot of a CMS signature; Apple reserves 9216 bytes.
const uint64_t MaxCmsSize = 1 << 20;
const size_t ReadSize = 1 << 20;

XarSignatureStatus fail(XarSignatureStatus status, const std::string &message,
                        std::string &error) {
  error = message;
  return status;
}

// The CMS signature of a package: detached SignedData over the same digest
// bytes as the RSA signature, padded with zeros to the size of its slot.
XarSignatureStatus verifyCms(const XarReader &reader,
                             const XarSignature &signature,
                             const util::Bytes &digest, const XarTrust &trust,
                             std::string &error) {
  const archive::Source &source = reader.getSource();
  const uint64_t heap = reader.heapOffset();

  if (!signature.valid || signature.size == 0 ||
      signature.size > MaxCmsSize)
    return fail(XAR_SIGNATURE_INVALID, "invalid size of the CMS signature",
                error);

  if (heap > source.size() || signature.offset > source.size() - heap ||
      signature.size > source.size() - heap - signature.offset)
    return fail(XAR_SIGNATURE_INVALID, "the CMS signature is cut off",
                error);

  util::Bytes slot(static_cast<size_t>(signature.size));

  if (!source.read(heap + signature.offset, slot.data(), slot.size(), error))
    return XAR_SIGNATURE_INVALID;

  der::Reader slotReader(slot);
  der::Element element;

  if (!slotReader.next(element))
    return fail(XAR_SIGNATURE_INVALID, "the CMS signature is not DER",
                error);

  for (size_t i = element.encodedSize; i < slot.size(); ++i) {
    if (slot[i] != 0)
      return fail(XAR_SIGNATURE_INVALID,
                  "data after the CMS signature in its slot", error);
  }

  cms::SignedData data;
  std::string reason;

  if (!cms::verify(element.getEncoding(), digest, data, reason))
    return fail(XAR_SIGNATURE_INVALID, "the CMS signature: " + reason,
                error);

  std::vector<x509::Certificate> path;

  if (!trust::verifyChain(data.chain.front(), data.certificates,
                          trust.anchors, trust.policy, path, reason))
    return fail(XAR_SIGNATURE_UNTRUSTED,
                "untrusted signer of the CMS signature: " + reason, error);

  return XAR_SIGNATURE_VALID;
}

} // unnamed namespace

XarTrust getAppleSoftwareUpdateTrust(int64_t time) {
  XarTrust trust;

  for (const AppleRootCertificate &root : getAppleRootCertificates())
    trust.anchors.push_back(root.der);

  trust.policy.time = time;
  trust.policy.extendedKeyUsage = OIDSoftwareUpdateSigning;
  trust.policy.signerExtensions.push_back(OIDSoftwareUpdateSigner);
  trust.policy.intermediateExtensions.push_back(OIDSoftwareUpdateCA);
  return trust;
}

XarSignatureStatus verifyXarSignature(const XarReader &reader,
                                      const XarTrust &trust,
                                      XarSignatureResult &result,
                                      std::string &error) {
  result = XarSignatureResult();
  const util::Bytes digest(reader.tocDigest().begin(),
                           reader.tocDigest().end());
  const XarSignature *rsa = nullptr;
  const XarSignature *cmsSignature = nullptr;

  for (const XarSignature &signature : reader.signatureElements()) {
    if (signature.style == "RSA" && !signature.extended) {
      if (rsa != nullptr)
        return fail(XAR_SIGNATURE_UNSUPPORTED,
                    "the archive has more than one RSA signature", error);

      rsa = &signature;
    } else if (signature.style == "CMS" && signature.extended) {
      if (cmsSignature != nullptr)
        return fail(XAR_SIGNATURE_UNSUPPORTED,
                    "the archive has more than one CMS signature", error);

      cmsSignature = &signature;
    } else {
      return fail(XAR_SIGNATURE_UNSUPPORTED,
                  "unsupported signature style \"" + signature.style + "\"",
                  error);
    }
  }

  if (rsa == nullptr)
    return fail(XAR_SIGNATURE_MISSING, "the archive has no RSA signature",
                error);

  if (digest.empty())
    return fail(XAR_SIGNATURE_MISSING,
                "the table of contents has no SHA-1 or SHA-256 checksum, "
                "which the signature would sign",
                error);

  if (!rsa->valid || rsa->certificates.empty())
    return fail(XAR_SIGNATURE_INVALID,
                "the RSA signature lacks its position or certificates",
                error);

  if (rsa->size == 0 || rsa->size > MaxSignatureSize)
    return fail(XAR_SIGNATURE_INVALID, "invalid size of the RSA signature",
                error);

  const archive::Source &source = reader.getSource();
  const uint64_t heap = reader.heapOffset();

  if (heap > source.size() || rsa->offset > source.size() - heap ||
      rsa->size > source.size() - heap - rsa->offset)
    return fail(XAR_SIGNATURE_INVALID, "the RSA signature is cut off", error);

  util::Bytes signature(static_cast<size_t>(rsa->size));

  if (!source.read(heap + rsa->offset, signature.data(), signature.size(),
                   error))
    return XAR_SIGNATURE_INVALID;

  std::vector<x509::Certificate> certificates;

  for (const std::vector<uint8_t> &der : rsa->certificates) {
    x509::Certificate certificate;

    if (!x509::parseCertificate(util::Bytes(der.begin(), der.end()),
                                certificate, error))
      return fail(XAR_SIGNATURE_INVALID,
                  "a certificate of the RSA signature: " + error, error);

    certificates.push_back(certificate);
  }

  const x509::Certificate &signer = certificates[0];

  if (signer.keyType != x509::RSA_KEY)
    return fail(XAR_SIGNATURE_INVALID, "the signer has no RSA key", error);

  const crypto::HashAlgorithm algorithm =
      digest.size() == 20 ? crypto::SHA1 : crypto::SHA256;
  std::string reason;

  if (!crypto::getBackend().verifyRSA(signer.rsaKey, algorithm,
                                      digest.data(), digest.size(),
                                      signature, reason))
    return fail(XAR_SIGNATURE_INVALID,
                "the RSA signature does not match the table of contents",
                error);

  std::vector<x509::Certificate> untrusted(certificates.begin() + 1,
                                           certificates.end());
  std::vector<x509::Certificate> path;

  if (!trust::verifyChain(signer, untrusted, trust.anchors, trust.policy,
                          path, reason))
    return fail(XAR_SIGNATURE_UNTRUSTED, "untrusted signer: " + reason,
                error);

  if (cmsSignature != nullptr) {
    const XarSignatureStatus status =
        verifyCms(reader, *cmsSignature, digest, trust, error);

    if (status != XAR_SIGNATURE_VALID)
      return status;

    result.checkedCms = true;
  }

  result.signer = signer.commonName;
  return XAR_SIGNATURE_VALID;
}

bool verifyXarMembers(const XarReader &reader, std::string &error) {
  std::vector<uint8_t> buffer;

  for (const XarFile &file : reader.files()) {
    if (!file.hasData)
      continue;

    crypto::HashAlgorithm algorithm = crypto::UNKNOWN_HASH_ALGORITHM;

    if (file.archivedChecksumStyle == "sha1")
      algorithm = crypto::SHA1;
    else if (file.archivedChecksumStyle == "sha256")
      algorithm = crypto::SHA256;
    else {
      error = file.path + ": no SHA-1 or SHA-256 checksum of the archived "
                          "data in the table";
      return false;
    }

    uint64_t offset = 0, length = 0;

    if (!reader.dataRange(file, offset, length, error)) {
      error = file.path + ": " + error;
      return false;
    }

    std::unique_ptr<crypto::Hasher> hasher =
        crypto::getBackend().createHasher(algorithm);
    buffer.resize(ReadSize);

    while (length > 0) {
      const size_t piece =
          static_cast<size_t>(length < ReadSize ? length : ReadSize);

      if (!reader.getSource().read(offset, buffer.data(), piece, error)) {
        error = file.path + ": " + error;
        return false;
      }

      hasher->update(buffer.data(), piece);
      offset += piece;
      length -= piece;
    }

    uint8_t digest[32];
    hasher->finish(digest);

    if (util::toHex(util::Bytes(digest,
                                digest + crypto::getDigestSize(algorithm))) !=
        util::asciiLower(file.archivedChecksum)) {
      error = file.path + ": the archived data does not match the " +
              file.archivedChecksumStyle + " checksum of the table";
      return false;
    }
  }

  return true;
}

} // namespace archive
