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

#include <cstdio>
#include <cstring>
#include <memory>

#include "common/base/util/civil-time.h"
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
const char *const OIDDevelopmentUpdateSigner = "1.2.840.113635.100.6.1.29.1";
const char *const OIDSoftwareUpdateCA = "1.2.840.113635.100.6.2.19";
// The purpose of the signers with the name "Development Update": one of the
// CA of 2007 (Xcode 3.2.6) and one of the CA of 2019 (Xcode 11.4 to 12.5
// beta 3).
const char *const OIDSoftwareUpdateSubPurpose = "1.2.840.113635.100.4.1.1";
const char *const OIDTimeStamping = "1.3.6.1.5.5.7.3.8";
// The installer identities of the developer program. 100.4.13 is the extended
// key usage of Installer Package Signing in Apple's Developer ID
// Certification Practice Statement (v3.3); 100.4.9 (Mac App Store installer)
// is only attested by third-party documentation. The marker extensions are
// those of Apple's certificate policy.
const char *const OIDInstallerSigningDeveloperID = "1.2.840.113635.100.4.13";
const char *const OIDInstallerSigningMac = "1.2.840.113635.100.4.9";
const char *const OIDDeveloperIDInstaller = "1.2.840.113635.100.6.1.14";
const char *const OIDMacInstaller = "1.2.840.113635.100.6.1.10";
const char *const OIDDeveloperIDCA = "1.2.840.113635.100.6.2.6";
const char *const OIDWWDRCA = "1.2.840.113635.100.6.2.1";
const char *const OIDTimestampCA = "1.2.840.113635.100.6.2.9";

// The SHA-256 of the DER encodings of two certificates of "Apple Software
// Update Certification Authority" (signed by Apple Root CA, with the
// extended key usage 1.2.840.113635.100.4.1 and no marker extension).
// Valid from 2007 to 2015; it issued the signers of Xcode 3.2.6 and 4.2.
const char *const Intermediate2007 =
    "420a0c9f7c837835113a0e7f62e6fd5975912ab2200259a8ffae98c6d4a3b1a7";
// Valid from 2011-10-24 to 2019-10-24; it issued the signer of Command Line
// Tools packages of 2013 to 2015, such as those for Xcode 6.3, and of .xip
// files from Xcode 8 to the GM seeds of Xcode 11.
const char *const Intermediate2011 =
    "ae4ba75765a2d91a9f866ee12ab153f8759bc1d129460e7db5ff45fc986f987a";

// How far a time-stamp may be ahead of the clock, in seconds.
const int64_t MaxTimestampAhead = 86400;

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
// Checks the signature and the time-stamp token, not the chains. Signed
// attributes may be missing only with 'allowDirect'.
XarSignatureStatus readCms(const XarReader &reader,
                           const XarSignature &signature,
                           const util::Bytes &digest, bool allowDirect,
                           cms::SignedData &data, std::string &error) {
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

  // Apple's productsign writes the CMS signature as BER with indefinite
  // lengths, the packages of Apple's software update as DER.
  size_t length = 0;

  if (!der::getBERLength(slot, length))
    return fail(XAR_SIGNATURE_INVALID, "the CMS signature is not DER or BER",
                error);

  for (size_t i = length; i < slot.size(); ++i) {
    if (slot[i] != 0)
      return fail(XAR_SIGNATURE_INVALID,
                  "data after the CMS signature in its slot", error);
  }

  std::string reason;

  if (!cms::verify(util::Bytes(slot.begin(), slot.begin() + length), digest,
                   data, reason))
    return fail(XAR_SIGNATURE_INVALID, "the CMS signature: " + reason,
                error);

  if (!data.hasSignedAttributes &&
      !(allowDirect && data.digestAlgorithm == crypto::SHA1 &&
        digest.size() == 20))
    return fail(XAR_SIGNATURE_INVALID,
                "the CMS signature: invalid signed attributes in the CMS "
                "signature",
                error);

  return XAR_SIGNATURE_VALID;
}

// Checks that the authority of the time-stamp token of 'data' chains to an
// anchor and was valid at the time of the token. The signature of the
// token was checked by cms::verify().
XarSignatureStatus checkTimestamp(const XarTrust &trust,
                                  const cms::SignedData &data,
                                  std::string &error) {
  if (data.timestamp > trust.time + MaxTimestampAhead)
    return fail(XAR_SIGNATURE_INVALID, "the time-stamp is in the future",
                error);

  if (data.timestampChain.empty())
    return fail(XAR_SIGNATURE_INVALID,
                "the time-stamp token has no certificate", error);

  trust::Policy policy = trust.timestamp;
  policy.time = data.timestamp;
  policy.allowExpired = false;
  std::vector<x509::Certificate> path;
  std::string reason;

  if (trust::verifyChain(data.timestampChain.front(), data.timestampChain,
                         trust.anchors, policy, path, reason))
    return XAR_SIGNATURE_VALID;

  for (const XarTimestampService &service : trust.otherTimestamps) {
    trust::Policy other = service.policy;
    other.time = data.timestamp;
    other.allowExpired = false;
    std::string otherReason;

    if (trust::verifyChain(data.timestampChain.front(), data.timestampChain,
                           service.anchors, other, path, otherReason))
      return XAR_SIGNATURE_VALID;
  }

  return fail(XAR_SIGNATURE_UNTRUSTED,
              "untrusted time-stamp authority: " + reason, error);
}

// Whether a certificate of 'untrusted' that signed 'signer' is of the kind
// that 'policy' requires of an intermediate: its marker extensions and, if
// it lists any, one of its fingerprints.
bool hasIssuerOfPolicy(const x509::Certificate &signer,
                       const std::vector<x509::Certificate> &untrusted,
                       const trust::Policy &policy) {
  for (const x509::Certificate &issuer : untrusted) {
    if (issuer.subjectName != signer.issuer)
      continue;

    bool fits = policy.intermediateFingerprints.empty();

    if (!fits) {
      const std::string fingerprint =
          util::toHex(crypto::hash(crypto::SHA256, issuer.der));

      for (const std::string &accepted : policy.intermediateFingerprints)
        fits = fits || accepted == fingerprint;
    }

    for (const std::string &oid : policy.intermediateExtensions)
      fits = fits && issuer.extensions.count(oid) != 0;

    std::string reason;

    if (fits && x509::isSignedBy(signer, issuer, reason))
      return true;
  }

  return false;
}

// How well a signer that 'policy' refused fits it, to choose the error that
// is shown: 0 without its purpose, else more for an issuer of the kind that
// the policy requires than for the marker extensions of the signer.
int rateFit(const x509::Certificate &signer,
            const std::vector<x509::Certificate> &untrusted,
            const trust::Policy &policy) {
  if (!signer.extendedKeyUsages.count(policy.extendedKeyUsage))
    return 0;

  bool marked = true;

  for (const std::string &oid : policy.signerExtensions)
    marked = marked && signer.extensions.count(oid) != 0;

  return 1 + (hasIssuerOfPolicy(signer, untrusted, policy) ? 2 : 0) +
         (marked ? 1 : 0);
}

// Checks 'signer' against the policies of 'trust' at 'time'. The error is
// that of the policy that fits the signer best (rateFit()), the first one of
// several.
bool verifySignerAt(const XarTrust &trust, const x509::Certificate &signer,
                    const std::vector<x509::Certificate> &given, int64_t time,
                    bool allowExpired, std::vector<x509::Certificate> &path,
                    size_t &matched, std::string &error) {
  // The supplemental intermediates are only candidates for the path; the
  // anchors are what 'trust' lists.
  std::vector<x509::Certificate> untrusted = given;

  for (const util::Bytes &der : trust.intermediates) {
    x509::Certificate certificate;
    std::string reason;

    if (x509::parseCertificate(der, certificate, reason))
      untrusted.push_back(certificate);
  }

  int shownFit = -1;
  error = "no policy for the signer";

  for (size_t i = 0; i < trust.signers.size(); ++i) {
    trust::Policy policy = trust.signers[i];
    policy.time = time;
    policy.allowExpired = allowExpired;
    std::string reason;

    if (trust::verifyChain(signer, untrusted, trust.anchors, policy, path,
                           reason)) {
      matched = i;
      return true;
    }

    const int fit = rateFit(signer, untrusted, policy);

    if (fit > shownFit) {
      error = reason;
      shownFit = fit;
    }
  }

  return false;
}

// The times that a signature gives for its signer.
struct SignerTimes {
  SignerTimes() : stamped(0), claimed(0), mustBeValidNow(false) {}

  int64_t stamped; // of the time-stamp token, 0 without one
  int64_t claimed; // the signing time of the CMS signature, 0 without one
  // Without a time-stamp token the claimed time is not enough.
  bool mustBeValidNow;
};

// Checks 'signer' at the time that counts, see "Time" in xar-signature.h.
// If it fails, sets 'expired' as in XarSignatureDetail, and 'path' only with
// it.
bool verifySigner(const XarTrust &trust, const x509::Certificate &signer,
                  const std::vector<x509::Certificate> &given,
                  const SignerTimes &times,
                  std::vector<x509::Certificate> &path, size_t &matched,
                  bool &expired, std::string &error) {
  const auto verifyAt = [&](int64_t time, bool allowExpired,
                            std::string &reason) {
    return verifySignerAt(trust, signer, given, time, allowExpired, path,
                          matched, reason);
  };

  if (times.stamped != 0)
    return verifyAt(times.stamped, false, error);

  // A certificate that is not valid yet fails here, whatever time the
  // signature claims.
  if (!verifyAt(trust.time, true, error))
    return false;

  if (trust.allowExpired)
    return true;

  if (times.claimed != 0 && !verifyAt(times.claimed, false, error)) {
    std::string reason;
    path.clear();
    expired = verifyAt(times.claimed, true, reason);
    return false;
  }

  if ((times.claimed == 0 || times.mustBeValidNow) &&
      !verifyAt(trust.time, false, error)) {
    expired = true;
    return false;
  }

  return true;
}

// The signer and the certificates of 'all' that lead from it to the root, as
// far as they are there (not a validated path).
std::vector<x509::Certificate> buildChain(
    const x509::Certificate &signer,
    const std::vector<x509::Certificate> &all) {
  std::vector<x509::Certificate> chain(1, signer);

  while (chain.size() < 10 &&
         chain.back().issuer != chain.back().subjectName) {
    const x509::Certificate *issuer = x509::findIssuer(chain.back(), all);

    if (!issuer)
      break;

    chain.push_back(*issuer);
  }

  return chain;
}

// Checks the RSA signature of the table digest with the key of its first
// certificate, not the chain, and sets its certificates and the result in
// 'detail'. A signature that does not match the digest is not an error:
// 'detail.rsaValid' stays false and 'value' has the signature for
// isOldRsaForm().
XarSignatureStatus readRsa(const XarReader &reader, const XarSignature &rsa,
                           const util::Bytes &digest, util::Bytes &value,
                           XarSignatureDetail &detail, std::string &error) {
  if (!rsa.valid || rsa.certificates.empty())
    return fail(XAR_SIGNATURE_INVALID,
                "the RSA signature lacks its position or certificates",
                error);

  if (rsa.size == 0 || rsa.size > MaxSignatureSize)
    return fail(XAR_SIGNATURE_INVALID, "invalid size of the RSA signature",
                error);

  const archive::Source &source = reader.getSource();
  const uint64_t heap = reader.heapOffset();

  if (heap > source.size() || rsa.offset > source.size() - heap ||
      rsa.size > source.size() - heap - rsa.offset)
    return fail(XAR_SIGNATURE_INVALID, "the RSA signature is cut off", error);

  util::Bytes signature(static_cast<size_t>(rsa.size));

  if (!source.read(heap + rsa.offset, signature.data(), signature.size(),
                   error))
    return XAR_SIGNATURE_INVALID;

  std::vector<x509::Certificate> certificates;

  for (const std::vector<uint8_t> &der : rsa.certificates) {
    x509::Certificate certificate;

    if (!x509::parseCertificate(util::Bytes(der.begin(), der.end()),
                                certificate, error))
      return fail(XAR_SIGNATURE_INVALID,
                  "a certificate of the RSA signature: " + error, error);

    certificates.push_back(certificate);
  }

  const x509::Certificate &signer = certificates[0];
  detail.certificates = certificates;
  detail.chain = buildChain(signer, certificates);

  if (signer.keyType != x509::RSA_KEY)
    return fail(XAR_SIGNATURE_INVALID, "the signer has no RSA key", error);

  const crypto::HashAlgorithm algorithm =
      digest.size() == 20 ? crypto::SHA1 : crypto::SHA256;
  std::string reason;
  detail.rsaValid = crypto::getBackend().verifyRSA(
      signer.rsaKey, algorithm, digest.data(), digest.size(), signature,
      reason);
  value.swap(signature);
  return XAR_SIGNATURE_VALID;
}

// Whether the RSA signature 'value' is the one of an old package (see
// xar-signature.h): the value of the CMS signature without signed attributes
// by the same signer, which is over the SHA-1 of the table digest.
bool isOldRsaForm(const x509::Certificate &signer, const util::Bytes &value,
                  const util::Bytes &digest, const cms::SignedData &data) {
  if (data.hasSignedAttributes || data.chain.front().der != signer.der ||
      value != data.signature || digest.size() != 20)
    return false;

  const util::Bytes outer = crypto::hash(crypto::SHA1, digest);
  std::string reason;
  return crypto::getBackend().verifyRSA(signer.rsaKey, crypto::SHA1,
                                        outer.data(), outer.size(), value,
                                        reason);
}

std::string formatDate(int64_t seconds) {
  const util::CivilTime time = util::toCivilTime(seconds);
  char buffer[64];
  snprintf(buffer, sizeof(buffer), "%04lld-%02d-%02d",
           static_cast<long long>(time.year), time.month, time.day);
  return buffer;
}

// "Apple Software Update Certification Authority" as "Apple Software
// Update CA".
std::string shortenName(std::string name) {
  const std::string full = "Certification Authority";
  const size_t at = name.find(full);

  if (at != std::string::npos)
    name.replace(at, full.size(), "CA");

  return name;
}

} // unnamed namespace

XarTrust getAppleSoftwareUpdateTrust(int64_t time) {
  XarTrust trust;

  for (const AppleRootCertificate &root : getAppleRootCertificates())
    if (root.fileName == "AppleIncRootCertificate.cer")
      trust.anchors.push_back(root.der);

  trust.time = time;

  trust::Policy current;
  current.extendedKeyUsage = OIDSoftwareUpdateSigning;
  current.signerExtensions.push_back(OIDSoftwareUpdateSigner);
  current.intermediateExtensions.push_back(OIDSoftwareUpdateCA);
  trust.signers.push_back(current);
  trust.signerNames.push_back("software update");

  // A policy of its own, so that the marker of one kind of signer does not
  // go with the purpose of the other.
  trust::Policy development;
  development.extendedKeyUsage = OIDSoftwareUpdateSubPurpose;
  development.issuerExtendedKeyUsage = OIDSoftwareUpdateSigning;
  development.signerExtensions.push_back(OIDDevelopmentUpdateSigner);
  development.intermediateExtensions.push_back(OIDSoftwareUpdateCA);
  trust.signers.push_back(development);
  trust.signerNames.push_back("software update (development)");

  // The older signers have no marker extension, nor have their
  // intermediates, which is why these are identified by their hashes.
  trust::Policy legacy;
  legacy.extendedKeyUsage = OIDSoftwareUpdateSubPurpose;
  legacy.issuerExtendedKeyUsage = OIDSoftwareUpdateSigning;
  legacy.intermediateFingerprints.push_back(Intermediate2007);
  trust.signers.push_back(legacy);
  trust.signerNames.push_back("software update (without markers)");
  // No signer with the sub-purpose is known from the CA of 2011.
  legacy.extendedKeyUsage = OIDSoftwareUpdateSigning;
  legacy.intermediateFingerprints.push_back(Intermediate2011);
  trust.signers.push_back(legacy);
  trust.signerNames.push_back("software update (without markers)");

  trust.timestamp.extendedKeyUsage = OIDTimeStamping;
  trust.timestamp.intermediateExtensions.push_back(OIDTimestampCA);
  return trust;
}

XarTrust getInstallerTrust(int64_t time,
                           const std::vector<util::Bytes> &extraAnchors) {
  // The software update policy has the roots and the policy of the
  // time-stamp authority; its signer policies are not used.
  XarTrust trust = getAppleSoftwareUpdateTrust(time);
  trust.signers.clear();
  trust.signerNames.clear();
  trust.anchors.insert(trust.anchors.end(), extraAnchors.begin(),
                       extraAnchors.end());

  trust::Policy developerID;
  developerID.extendedKeyUsage = OIDInstallerSigningDeveloperID;
  developerID.signerExtensions.push_back(OIDDeveloperIDInstaller);
  developerID.intermediateExtensions.push_back(OIDDeveloperIDCA);
  trust.signers.push_back(developerID);
  trust.signerNames.push_back("Developer ID Installer");

  trust::Policy macInstaller;
  macInstaller.extendedKeyUsage = OIDInstallerSigningMac;
  macInstaller.signerExtensions.push_back(OIDMacInstaller);
  macInstaller.intermediateExtensions.push_back(OIDWWDRCA);
  trust.signers.push_back(macInstaller);
  trust.signerNames.push_back("3rd Party Mac Developer Installer");
  trust.oldPackageForms = true;
  return trust;
}

std::string describeAppleSignature(const XarSignatureResult &result,
                                   bool verdict) {
  const bool signerExpired = result.signerNotAfter < result.now;
  const bool issuerExpired = result.issuerNotAfter < result.now;
  std::string text = verdict ? "Apple signature: ok" : "Apple signature";
  std::string details;

  if (!result.signer.empty())
    details = "certificate \"" + result.signer + "\", ";

  details += shortenName(result.issuer) + ", ";

  if (!signerExpired && !issuerExpired)
    return text + " (" + details + "valid until " +
           formatDate(result.signerNotAfter) + ")";

  if (result.signedAt != 0)
    text += ", valid when signed on " + formatDate(result.signedAt);
  else if (signerExpired && issuerExpired)
    text += ", but the certificates have expired";
  else if (signerExpired)
    text += ", but the certificate has expired";
  else
    text += ", but the CA certificate has expired";

  details += signerExpired
                 ? "expired " + formatDate(result.signerNotAfter)
                 : "valid until " + formatDate(result.signerNotAfter);

  if (issuerExpired)
    details += ", CA expired " + formatDate(result.issuerNotAfter);

  return text + " (" + details + ")";
}

XarSignatureStatus verifyXarSignature(const XarReader &reader,
                                      const XarTrust &trust,
                                      XarSignatureResult &result,
                                      std::string &error) {
  XarSignatureDetail detail;
  const XarSignatureStatus status =
      inspectXarSignature(reader, trust, detail, error);
  result = detail.result;
  return status;
}

XarSignatureStatus inspectXarSignature(const XarReader &reader,
                                       const XarTrust &trust,
                                       XarSignatureDetail &detail,
                                       std::string &error) {
  detail = XarSignatureDetail();
  XarSignatureResult &result = detail.result;
  detail.hasSignatures = !reader.signatureElements().empty();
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

  if (rsa == nullptr && cmsSignature == nullptr)
    return fail(XAR_SIGNATURE_MISSING,
                "the archive has no RSA or CMS signature", error);

  if (digest.empty())
    return fail(XAR_SIGNATURE_MISSING,
                "the table of contents has no SHA-1 or SHA-256 checksum, "
                "which the signature would sign",
                error);

  const char *const rsaMismatch =
      "the RSA signature does not match the table of contents";
  util::Bytes rsaValue;

  if (rsa != nullptr) {
    const XarSignatureStatus status =
        readRsa(reader, *rsa, digest, rsaValue, detail, error);

    if (status != XAR_SIGNATURE_VALID)
      return status;

    // Only the old form, which needs the CMS signature, can still pass.
    if (!detail.rsaValid &&
        (!trust.oldPackageForms || cmsSignature == nullptr))
      return fail(XAR_SIGNATURE_INVALID, rsaMismatch, error);
  }

  cms::SignedData cmsData;
  int64_t signedAt = 0;

  if (cmsSignature != nullptr) {
    detail.hasCms = true;
    XarSignatureStatus status =
        readCms(reader, *cmsSignature, digest,
                trust.oldPackageForms && rsa != nullptr, cmsData, error);
    detail.cmsValid = status == XAR_SIGNATURE_VALID;

    if (rsa != nullptr && !detail.rsaValid) {
      if (!detail.cmsValid ||
          !isOldRsaForm(detail.certificates.front(), rsaValue, digest,
                        cmsData))
        return fail(XAR_SIGNATURE_INVALID, rsaMismatch, error);

      detail.rsaValid = true;
    } else if (rsa != nullptr && detail.cmsValid &&
               !cmsData.hasSignedAttributes &&
               cmsData.chain.front().der != detail.certificates.front().der) {
      return fail(XAR_SIGNATURE_INVALID,
                  "the CMS signature without signed attributes is not of the "
                  "signer of the RSA signature",
                  error);
    }

    if (rsa == nullptr) {
      detail.certificates = cmsData.certificates;
      detail.chain = cmsData.chain;
    }

    if (status == XAR_SIGNATURE_VALID && cmsData.timestamp != 0) {
      detail.timestamp = cmsData.timestamp;
      status = checkTimestamp(trust, cmsData, error);
      detail.timestampTrusted = status == XAR_SIGNATURE_VALID;
      signedAt = cmsData.timestamp;
    }

    if (status != XAR_SIGNATURE_VALID)
      return status;
  }

  if (rsa == nullptr) {
    // Nothing but the CMS signature vouches for the archive.
    if (!cmsData.strict)
      return fail(XAR_SIGNATURE_INVALID,
                  "the CMS signature is not a detached signature with one "
                  "content type and one message digest",
                  error);

    if (signedAt == 0 && trust.cmsNeedsTimestamp)
      return fail(XAR_SIGNATURE_UNTRUSTED,
                  "a CMS signature without an RSA signature needs a "
                  "time-stamp",
                  error);
  }

  std::vector<x509::Certificate> path;
  std::string reason;
  size_t matched = 0;
  SignerTimes times;
  times.stamped = signedAt;
  times.claimed = cmsData.signingTime;
  times.mustBeValidNow = rsa == nullptr;
  int64_t checkedAt = signedAt;

  if (rsa != nullptr) {
    const x509::Certificate &signer = detail.certificates.front();
    const std::vector<x509::Certificate> untrusted(
        detail.certificates.begin() + 1, detail.certificates.end());

    SignerTimes rsaTimes = times;

    // The times are those of the CMS signature, so the RSA signature gets
    // them only if the same certificate made it.
    if (cmsSignature != nullptr && cmsData.chain.front().der != signer.der)
      rsaTimes = SignerTimes();

    checkedAt = rsaTimes.stamped;

    if (!verifySigner(trust, signer, untrusted, rsaTimes, path, matched,
                      detail.expired, reason)) {
      detail.path = path;
      return fail(XAR_SIGNATURE_UNTRUSTED, "untrusted signer: " + reason,
                  error);
    }
  }

  if (cmsSignature != nullptr) {
    std::vector<x509::Certificate> cmsPath;
    size_t cmsMatched = 0;

    if (!verifySigner(trust, cmsData.chain.front(), cmsData.certificates, times,
                      cmsPath, cmsMatched, detail.expired, reason)) {
      detail.path = cmsPath;
      return fail(XAR_SIGNATURE_UNTRUSTED,
                  "untrusted signer of the CMS signature: " + reason,
                  error);
    }

    if (rsa == nullptr) {
      path = cmsPath;
      matched = cmsMatched;
    }
  }

  detail.path = path;
  detail.policy = matched < trust.signerNames.size()
                      ? trust.signerNames[matched]
                      : std::string();
  result.signer = path[0].commonName;
  result.issuer = path[1].commonName;
  result.checkedRsa = rsa != nullptr;
  result.checkedCms = cmsSignature != nullptr;
  result.signedAt = checkedAt;
  result.now = trust.time;
  result.signerNotAfter = path[0].notAfter;
  result.issuerNotAfter = path[1].notAfter;
  return XAR_SIGNATURE_VALID;
}

namespace {

// Compares the archived bytes of 'file', a member or an attribute, with its
// checksum in the table.
bool checkArchived(const XarReader &reader, const XarFile &file,
                   const std::string &name, std::vector<uint8_t> &buffer,
                   std::string &error) {
  crypto::HashAlgorithm algorithm = crypto::UNKNOWN_HASH_ALGORITHM;

  if (file.archivedChecksumStyle == "sha1")
    algorithm = crypto::SHA1;
  else if (file.archivedChecksumStyle == "sha256")
    algorithm = crypto::SHA256;
  else {
    error = name + ": no SHA-1 or SHA-256 checksum of the archived "
                        "data in the table";
    return false;
  }

  uint64_t offset = 0, length = 0;

  if (!reader.dataRange(file, offset, length, error)) {
    error = name + ": " + error;
    return false;
  }

  std::unique_ptr<crypto::Hasher> hasher =
      crypto::getBackend().createHasher(algorithm);
  buffer.resize(ReadSize);

  while (length > 0) {
    const size_t piece =
        static_cast<size_t>(length < ReadSize ? length : ReadSize);

    if (!reader.getSource().read(offset, buffer.data(), piece, error)) {
      error = name + ": " + error;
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
    error = name + ": the archived data does not match the " +
            file.archivedChecksumStyle + " checksum of the table";
    return false;
  }

  return true;
}

} // unnamed namespace

bool verifyXarMembers(const XarReader &reader, std::string &error) {
  std::vector<uint8_t> buffer;

  for (const XarFile &file : reader.files()) {
    if (file.hasData &&
        !checkArchived(reader, file, file.path, buffer, error))
      return false;
  }

  return true;
}

bool verifyXarAttributes(const XarReader &reader, std::string &error) {
  std::vector<uint8_t> buffer;

  for (const XarFile &file : reader.files()) {
    for (const XarAttribute &attribute : reader.attributes(file)) {
      const std::string name = file.path + " (" + attribute.name + ")";

      if (!attribute.data.hasData) {
        error = name + ": no data for the attribute";
        return false;
      }

      if (!checkArchived(reader, attribute.data, name, buffer, error))
        return false;
    }
  }

  return true;
}

XarSignatureStatus inspectPackageSignature(
    const XarReader &reader, int64_t time,
    const std::vector<util::Bytes> &extraAnchors,
    const std::vector<XarTimestampService> &timestampServices,
    XarSignatureDetail &detail, bool &software, std::string &error) {
  software = false;
  // Apple's pkgutil refuses expired certificates, which xc-unpack accepts
  // for old packages. It accepts a CMS signature alone without a time-stamp,
  // but for Apple's own packages the stricter rule stays.
  XarTrust trust = getAppleSoftwareUpdateTrust(time);
  trust.allowExpired = false;
  trust.oldPackageForms = true;
  const XarSignatureStatus status =
      inspectXarSignature(reader, trust, detail, error);

  if (status == XAR_SIGNATURE_VALID) {
    software = true;
    return status;
  }

  if (status == XAR_SIGNATURE_INVALID || detail.expired)
    return status;

  trust = getInstallerTrust(time, extraAnchors);
  trust.allowExpired = false;
  trust.cmsNeedsTimestamp = false;
  trust.otherTimestamps = timestampServices;
  return inspectXarSignature(reader, trust, detail, error);
}

} // namespace archive
