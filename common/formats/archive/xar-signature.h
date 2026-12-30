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

#ifndef OSXCROSS_COMMON_FORMATS_ARCHIVE_XAR_SIGNATURE_H
#define OSXCROSS_COMMON_FORMATS_ARCHIVE_XAR_SIGNATURE_H

// Apple's signatures of XAR archives (.xip, .pkg). xar signs the digest of
// the compressed table of contents that the heap holds (SHA-1 in every
// archive of Apple that was examined, see XarReader::tocDigest()):
//
//   - <signature style="RSA">: RSA PKCS#1 v1.5 over that digest, with the
//     certificates in <KeyInfo>, the signer first;
//   - <x-signature style="CMS">: detached CMS SignedData over the same
//     digest bytes, in packages besides the RSA signature or, as in the
//     Command Line Tools for Xcode 27.3, alone.
//
// The table holds the checksum of each member's archived bytes, so the
// signature covers the data only together with those checksums
// (verifyXarMembers()).
//
// Policy: the archive must have an RSA or a CMS signature, at most one of
// each, and every one it has must verify and chain to an anchor for the
// purpose of the policy (the CMS signature with cms::verify(), including its
// time-stamp token). So an RSA signature that fails is an error, whatever the
// CMS signature is. A CMS signature without an RSA signature must also
// conform to RFC 5652 (cms::SignedData::strict) and, unless
// XarTrust::cmsNeedsTimestamp is false, have a time-stamp token. Other styles
// fail. The CMS signature may be DER or BER with indefinite lengths.
//
// Old packages (XarTrust::oldPackageForms): productsign of 2018 to 2021 wrote
// CMS signatures without signed attributes, so their signature value covers
// the table digest itself. Some of 2019 to 2021 also put that same value into
// the RSA slot, where it is a signature over the SHA-1 of the table digest.
// Both forms are accepted only with SHA-1 and with an RSA signature of the
// signer of the CMS signature, and the second only if both signature values
// are equal.
//
// Time: with a CMS signature that has a time-stamp token, the token must
// verify (its authority chains to an anchor, has the extended key usage
// timeStamping and was valid at the time of the token) and the signer's
// chain is checked at the time of the token, as it was valid then. The RSA
// signature uses that time only if its signer is the CMS signer. Without a
// token, the chain is checked at the current time, except that the signer
// and the intermediates may have expired (trust::Policy::allowExpired).
// Apple's signatures of 2015 and earlier have no token and expired
// certificates, and the result tells the caller. With XarTrust::allowExpired
// false the rule is that of Apple's pkgutil (macOS 26): the chain must have
// been valid at the signing time that the CMS signature claims, for an RSA
// signature only if its signer is the CMS signer; without a signing time it
// must be valid now. Unlike pkgutil, a claimed signing time does not help
// certificates that are not valid yet, nor expired ones of a CMS signature
// without an RSA signature.

#include <cstdint>
#include <string>
#include <vector>

#include "common/base/util/bytes.h"
#include "common/crypto/trust/chain.h"
#include "common/formats/archive/xar.h"

namespace archive {

enum XarSignatureStatus {
  XAR_SIGNATURE_VALID,
  XAR_SIGNATURE_MISSING,     // no signature, or no table digest
  XAR_SIGNATURE_UNSUPPORTED, // an unknown style or digest
  XAR_SIGNATURE_INVALID,     // malformed, or the signature does not match
  // The signer or the time-stamp authority does not chain to an anchor or was
  // not valid at the time that counts, or a CMS signature without an RSA
  // signature lacks the time-stamp token that XarTrust asks for.
  XAR_SIGNATURE_UNTRUSTED
};

// A time-stamp service with its own roots, which are no anchors for signers.
struct XarTimestampService {
  std::vector<util::Bytes> anchors;
  trust::Policy policy;
};

struct XarTrust {
  XarTrust()
      : time(0), allowExpired(true), cmsNeedsTimestamp(true),
        oldPackageForms(false) {}

  // The only certificates that end a path.
  std::vector<util::Bytes> anchors;
  // Intermediates that may be used to build a path, in addition to the
  // certificates of the signature. They are never anchors.
  std::vector<util::Bytes> intermediates;
  int64_t time; // now, in seconds since 1970
  // The kinds of signer that are accepted; a signer must pass one of them.
  // Their 'time' and 'allowExpired' are set by verifyXarSignature().
  std::vector<trust::Policy> signers;
  // A name for each of 'signers' (for XarSignatureDetail::policy); may be
  // shorter than 'signers'.
  std::vector<std::string> signerNames;
  // The policy of the time-stamp authority.
  trust::Policy timestamp;
  // Without a time-stamp token: accept a signer and intermediates that have
  // expired, whatever signing time the CMS signature claims. If false, see
  // "Time" above.
  bool allowExpired;
  // Whether a CMS signature without an RSA signature needs a time-stamp token.
  bool cmsNeedsTimestamp;
  // Accept the two forms of old packages (see above).
  bool oldPackageForms;
  // Accepted besides 'anchors' with 'timestamp', each with its own policy.
  std::vector<XarTimestampService> otherTimestamps;
};

// The built-in Apple roots (apple-roots.h) with the policies of Apple's
// software update signer, with 'time' as the current time (seconds since
// 1970):
//   - since 2019: extended key usage 1.2.840.113635.100.4.1, the signer
//     extension 1.2.840.113635.100.6.1.29.2 and the intermediate extension
//     1.2.840.113635.100.6.2.19;
//   - "Development Update" of 2019 (Xcode 11.4 to 12.5 beta 3): extended
//     key usage 1.2.840.113635.100.4.1.1, the signer extension
//     1.2.840.113635.100.6.1.29.1 and the same intermediate extension. The
//     purpose of one kind with the signer extension of the other fails;
//   - signers without marker extensions, under two intermediates without
//     them, which are identified by their SHA-256 and have the extended
//     key usage 1.2.840.113635.100.4.1: that of 2007 to 2015 (Xcode 3 and
//     4) for signers with 100.4.1.1 or 100.4.1, and that of 2011 to 2019
//     (Command Line Tools of 2013 to 2015, .xip files from Xcode 8 to the
//     GM seeds of Xcode 11) for signers with 100.4.1.
// The time-stamp authority has the extended key usage timeStamping and its
// intermediate the extension 1.2.840.113635.100.6.2.9. No revocation check.
// 'allowExpired' and 'cmsNeedsTimestamp' are true.
XarTrust getAppleSoftwareUpdateTrust(int64_t time);

// The built-in Apple roots (apple-roots.h) with the policies of the
// installer signers of Apple's developer program: "Developer ID Installer"
// (leaf marker 1.2.840.113635.100.6.1.14, under the intermediate marked
// 1.2.840.113635.100.6.2.6) and "3rd Party Mac Developer Installer" (leaf
// marker 1.2.840.113635.100.6.1.10, under the intermediate marked
// 1.2.840.113635.100.6.2.1). The time-stamp authority is that of
// getAppleSoftwareUpdateTrust(). The policies are separate from those of
// the software update signer: a package signed by an installer identity is
// not accepted by getAppleSoftwareUpdateTrust() and the other way round.
// 'extraAnchors' are more trusted roots (DER), for test authorities; an
// intermediate is never an anchor. No revocation check, no trust settings
// of the user. 'allowExpired', 'cmsNeedsTimestamp' and 'oldPackageForms' are
// true.
XarTrust getInstallerTrust(int64_t time,
                           const std::vector<util::Bytes> &extraAnchors =
                               std::vector<util::Bytes>());

struct XarSignatureResult {
  XarSignatureResult()
      : checkedRsa(false), checkedCms(false), signedAt(0), now(0),
        signerNotAfter(0), issuerNotAfter(0) {}

  // The common name of the signer: that of the RSA signature, or of the CMS
  // signature if there is no RSA signature.
  std::string signer;
  std::string issuer; // the common name of its issuer
  bool checkedRsa;    // the archive had an RSA signature, and it passed
  bool checkedCms;    // the archive had a CMS signature, and it passed
  // The time of the time-stamp token under which the chain was checked;
  // 0 if there was none, or the RSA signer is another one than the CMS
  // signer.
  int64_t signedAt;
  int64_t now;            // XarTrust::time
  int64_t signerNotAfter; // the end of the validity of the signer
  int64_t issuerNotAfter; // and of its issuer
};

// The text for the user: "Apple signature: ok (certificate "Software
// Update", Apple Software Update CA, valid until 2029-04-14)", or with an
// expired certificate "ok, but the certificate has expired (...)" and with
// a time-stamp "ok, valid when signed on 2019-10-04 (...)". Dates are in
// UTC. Without 'verdict' the ": ok" is left out, for a list of the checks
// that passed: "Apple signature, but the certificate has expired (...)".
// An empty signer omits the certificate name for opaque identifiers.
std::string describeAppleSignature(const XarSignatureResult &result,
                                   bool verdict);

inline std::string describeXarSignature(const XarSignatureResult &result,
                                        bool verdict) {
  return describeAppleSignature(result, verdict);
}

// What inspectXarSignature() found, as far as it got. Every field that is
// not set stays at its initial value.
struct XarSignatureDetail {
  XarSignatureDetail()
      : hasSignatures(false), rsaValid(false), hasCms(false), cmsValid(false),
        timestamp(0), timestampTrusted(false), expired(false) {}

  bool hasSignatures; // the table has a <signature> or <x-signature>
  // The certificates of the RSA signature, the signer first, and the
  // signer's chain as far as the issuers are among them (also when the
  // signer is not trusted). Without an RSA signature, those of the CMS
  // signature in its order, if it is valid, and the chain of its signer.
  std::vector<x509::Certificate> certificates;
  std::vector<x509::Certificate> chain;
  bool rsaValid; // the RSA signature matches the digest of the table
  bool hasCms;
  bool cmsValid; // the CMS signature and its time-stamp token verify
  // The time of the time-stamp token of the CMS signature, 0 if it has
  // none, and whether its authority chains to an anchor.
  int64_t timestamp;
  bool timestampTrusted;
  // The signature has no time-stamp and is refused only because a certificate
  // of a chain that is trusted otherwise has expired (XarTrust::allowExpired
  // false).
  bool expired;
  // The path from the signer to the anchor, if the signer is trusted or
  // 'expired', and the name of the policy that accepted it, if it is trusted.
  std::vector<x509::Certificate> path;
  std::string policy;
  XarSignatureResult result; // as verifyXarSignature() gives it
};

// Checks the signatures of an opened archive as described above, and tells
// what was found on the way: also for a signature that is not trusted or not
// valid, 'detail' has what could be read. The status and the error are those
// of verifyXarSignature().
XarSignatureStatus inspectXarSignature(const XarReader &reader,
                                       const XarTrust &trust,
                                       XarSignatureDetail &detail,
                                       std::string &error);

// The signature of a .pkg as Apple's "pkgutil --check-signature" judges it:
// with the policy of the software update signer, else with that of the
// installer identities ('extraAnchors' are more trusted roots for those, and
// 'timestampServices' more time-stamp authorities). Certificates must not
// have expired at 'time' unless a time-stamp says when the package was
// signed, or the CMS signature claims a time (see "Time" above). 'software'
// tells that the first policy accepted it.
XarSignatureStatus inspectPackageSignature(
    const XarReader &reader, int64_t time,
    const std::vector<util::Bytes> &extraAnchors,
    const std::vector<XarTimestampService> &timestampServices,
    XarSignatureDetail &detail, bool &software, std::string &error);

// Checks the signatures of an opened archive as described above.
XarSignatureStatus verifyXarSignature(const XarReader &reader,
                                      const XarTrust &trust,
                                      XarSignatureResult &result,
                                      std::string &error);

// Reads the archived bytes of every member with data and compares them with
// the <archived-checksum> of the table (sha1 or sha256). Fails for a member
// without such a checksum and for a mismatch. The bytes are read once more
// when the member is used; a file that changes between the two reads is not
// detected.
bool verifyXarMembers(const XarReader &reader, std::string &error);

// The same for the extended attributes (<ea>) of the members, which
// verifyXarMembers() leaves out. An attribute without the numbers of its data
// or without a checksum fails.
bool verifyXarAttributes(const XarReader &reader, std::string &error);

} // namespace archive

#endif // OSXCROSS_COMMON_FORMATS_ARCHIVE_XAR_SIGNATURE_H
