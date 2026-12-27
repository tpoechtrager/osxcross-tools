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

#include "common/crypto/trust/chain.h"

#include <algorithm>

#include "common/base/util/text.h"
#include "common/crypto/crypto.h"

namespace trust {

namespace {

const char *const OIDBasicConstraints = "2.5.29.19";
const char *const OIDKeyUsage = "2.5.29.15";
const char *const OIDExtendedKeyUsage = "2.5.29.37";
const char *const OIDAnyExtendedKeyUsage = "2.5.29.37.0";

// Certificates between the signer and the anchor; Apple's chains have one.
const size_t MaxIntermediates = 6;

// Signatures checked for one signer. Certificates that issued each other
// allow a number of paths that grows with a power of their number.
const size_t MaxSignatureChecks = 200;

bool fail(const std::string &message, std::string &error) {
  error = message;
  return false;
}

bool contains(const std::vector<std::string> &list, const std::string &oid) {
  return std::find(list.begin(), list.end(), oid) != list.end();
}

std::string describe(const x509::Certificate &certificate) {
  if (certificate.commonName.empty())
    return "a certificate without a common name";

  return "\"" + certificate.commonName + "\"";
}

// The checks of every certificate of the path. 'known' are the critical
// extensions that the caller checks besides the three of RFC 5280 that
// verifyChain() handles itself.
bool checkCertificate(const x509::Certificate &certificate,
                      const Policy &policy,
                      const std::vector<std::string> &known, bool mayExpire,
                      std::string &error) {
  if (certificate.hasDuplicateExtension)
    return fail(describe(certificate) + " has an extension twice", error);

  if (!policy.ignoreValidity) {
    if (policy.time < certificate.notBefore)
      return fail(describe(certificate) + " is not valid yet", error);

    if (policy.time > certificate.notAfter &&
        !(mayExpire && policy.allowExpired))
      return fail(describe(certificate) + " has expired", error);
  }

  const std::string arc = policy.knownExtensionArc + ".";

  for (const std::string &oid : certificate.criticalExtensions) {
    if (oid != OIDBasicConstraints && oid != OIDKeyUsage &&
        oid != OIDExtendedKeyUsage && !contains(known, oid) &&
        (policy.knownExtensionArc.empty() ||
         oid.compare(0, arc.size(), arc) != 0))
      return fail(describe(certificate) +
                      " has an unsupported critical extension " + oid,
                  error);
  }

  return true;
}

// The checks of a certificate that issued another one. 'below' is the
// number of intermediates between it and the signer.
bool checkIssuer(const x509::Certificate &issuer, size_t below,
                 const Policy &policy, std::string &error) {
  if (!issuer.hasBasicConstraints || !issuer.isCA)
    return fail(describe(issuer) + " is not a certification authority",
                error);

  if (issuer.hasKeyUsage &&
      (issuer.keyUsage & x509::KeyUsageKeyCertSign) == 0)
    return fail(describe(issuer) + " may not sign certificates", error);

  if (issuer.pathLength >= 0 &&
      below > static_cast<size_t>(issuer.pathLength))
    return fail(describe(issuer) + " allows a shorter path", error);

  // As Apple's and Microsoft's verifiers do: an issuer limited to other
  // purposes cannot issue a signer for this one.
  const std::string &purpose = policy.issuerExtendedKeyUsage.empty()
                                   ? policy.extendedKeyUsage
                                   : policy.issuerExtendedKeyUsage;

  if (!purpose.empty() && !issuer.extendedKeyUsages.empty() &&
      !issuer.extendedKeyUsages.count(purpose) &&
      !issuer.extendedKeyUsages.count(OIDAnyExtendedKeyUsage))
    return fail(describe(issuer) + " is not valid for the purpose " +
                    purpose,
                error);

  return true;
}

bool checkSigner(const x509::Certificate &signer, const Policy &policy,
                 std::string &error) {
  if (!checkCertificate(signer, policy, policy.signerExtensions, true,
                        error))
    return false;

  if (signer.hasBasicConstraints && signer.isCA && !policy.allowCASigner)
    return fail("the signer " + describe(signer) +
                    " is a certification authority",
                error);

  if (signer.hasKeyUsage ? (signer.keyUsage & policy.signerKeyUsage) == 0
                         : policy.requireKeyUsage)
    return fail("the signer " + describe(signer) +
                    " may not make digital signatures",
                error);

  if (!policy.extendedKeyUsage.empty() &&
      !signer.extendedKeyUsages.count(policy.extendedKeyUsage))
    return fail("the signer " + describe(signer) +
                    " is not valid for the purpose " +
                    policy.extendedKeyUsage,
                error);

  for (const std::string &oid : policy.signerExtensions) {
    if (!signer.extensions.count(oid))
      return fail("the signer " + describe(signer) +
                      " lacks the extension " + oid,
                  error);
  }

  return true;
}

struct Search {
  const std::vector<x509::Certificate> &untrusted;
  const std::vector<x509::Certificate> &anchors;
  const Policy &policy;
  std::vector<bool> used;
  size_t signatureChecks;
  std::vector<x509::Certificate> path;
  std::string error;

  Search(const std::vector<x509::Certificate> &untrusted,
         const std::vector<x509::Certificate> &anchors, const Policy &policy)
      : untrusted(untrusted), anchors(anchors), policy(policy),
        used(untrusted.size(), false), signatureChecks(0) {}

  bool isAnchor(const x509::Certificate &certificate) const {
    for (const x509::Certificate &anchor : anchors) {
      if (anchor.der == certificate.der)
        return true;
    }

    return false;
  }

  bool isIssuer(const x509::Certificate &candidate,
                const x509::Certificate &certificate) {
    if (candidate.subjectName != certificate.issuer ||
        candidate.der == certificate.der ||
        signatureChecks > MaxSignatureChecks)
      return false;

    if (++signatureChecks > MaxSignatureChecks)
      return fail("too many possible certificate chains", error);

    std::string reason;

    if (!x509::isSignedBy(certificate, candidate, reason))
      return fail(describe(certificate) + " is not signed by " +
                      describe(candidate) + ": " + reason,
                  error);

    return true;
  }

  // An expired certificate must have been issued while its issuer was valid.
  bool isIssuedInValidity(const x509::Certificate &certificate,
                          const x509::Certificate &issuer) {
    if (!policy.allowExpired || policy.ignoreValidity ||
        (certificate.notBefore >= issuer.notBefore &&
         certificate.notBefore <= issuer.notAfter))
      return true;

    return fail(describe(certificate) + " was issued outside the " +
                    "validity of " + describe(issuer),
                error);
  }

  // Extends 'path' from its last certificate, depth first.
  bool extend() {
    const x509::Certificate current = path.back();
    const size_t below = path.size() - 1;

    for (const x509::Certificate &anchor : anchors) {
      if (isIssuer(anchor, current) &&
          checkCertificate(anchor, policy, {}, false, error) &&
          checkIssuer(anchor, below, policy, error) &&
          isIssuedInValidity(current, anchor)) {
        path.push_back(anchor);
        return true;
      }
    }

    if (below >= MaxIntermediates)
      return signatureChecks <= MaxSignatureChecks &&
             fail("the certificate chain is too long", error);

    for (size_t i = 0; i < untrusted.size(); ++i) {
      const x509::Certificate &candidate = untrusted[i];

      // A self-issued certificate of the archive is a root that is not an
      // anchor; it would only hide the reason why the anchors failed.
      if (used[i] || isAnchor(candidate) ||
          candidate.subjectName == candidate.issuer ||
          !isIssuer(candidate, current) ||
          !checkCertificate(candidate, policy,
                            policy.intermediateExtensions, true, error) ||
          !checkIssuer(candidate, below, policy, error) ||
          !isIssuedInValidity(current, candidate))
        continue;

      if (policy.intermediatesNeedPurpose &&
          candidate.extendedKeyUsages.empty()) {
        fail(describe(candidate) + " does not list the purpose of the signer",
             error);
        continue;
      }

      bool marked = true;

      for (const std::string &oid : policy.intermediateExtensions) {
        if (!candidate.extensions.count(oid)) {
          marked = fail(describe(candidate) + " lacks the extension " + oid,
                        error);
          break;
        }
      }

      if (!marked)
        continue;

      if (!policy.intermediateFingerprints.empty()) {
        const std::string fingerprint =
            util::toHex(crypto::hash(crypto::SHA256, candidate.der));

        if (!contains(policy.intermediateFingerprints, fingerprint)) {
          fail(describe(candidate) + " is not a certificate that is "
                                     "accepted as an intermediate (SHA-256 " +
                   fingerprint + ")",
               error);
          continue;
        }
      }

      used[i] = true;
      path.push_back(candidate);

      if (extend())
        return true;

      path.pop_back();
      used[i] = false;
    }

    if (error.empty())
      error = "no trusted issuer of " + describe(current);

    return false;
  }
};

} // unnamed namespace

bool verifyChain(const x509::Certificate &signer,
                 const std::vector<x509::Certificate> &untrusted,
                 const std::vector<util::Bytes> &anchors,
                 const Policy &policy,
                 std::vector<x509::Certificate> &path, std::string &error) {
  std::vector<x509::Certificate> parsed(anchors.size());

  for (size_t i = 0; i < anchors.size(); ++i) {
    if (!x509::parseCertificate(anchors[i], parsed[i], error))
      return fail("invalid trust anchor: " + error, error);
  }

  if (!checkSigner(signer, policy, error))
    return false;

  Search search(untrusted, parsed, policy);
  search.path.push_back(signer);

  if (!(policy.allowCASigner && search.isAnchor(signer)) && !search.extend())
    return fail(search.error, error);

  path = search.path;
  return true;
}

} // namespace trust
