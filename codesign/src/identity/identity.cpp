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

#include "identity/identity.h"

#include "common/codesign/blob/blob.h"
#include "common/codesign/requirements/requirements.h"
#include "common/crypto/cms/cms.h"
#include "common/crypto/cms/timestamp-client.h"
#include "common/crypto/crypto.h"
#include "common/codesign/signature/code-directory.h"
#include "common/codesign/signature/slots.h"
#include "common/codesign/verify/cms.h"
#include "common/tls/tls.h"

namespace identity {

namespace {

const char *const OIDDeveloperIDCA = "1.2.840.113635.100.6.2.6";
const char *const OIDDeveloperIDApplication = "1.2.840.113635.100.6.1.13";
const char *const OIDCodeSigning = "1.3.6.1.5.5.7.3.3";
const char *const OIDWWDRCA = "1.2.840.113635.100.6.2.1";

std::string quote(const std::string &text) {
  std::string out = "\"";

  for (char c : text) {
    if (c == '"' || c == '\\')
      out += '\\';

    out += c;
  }

  return out + "\"";
}

// Measured with codesign on macOS 26: it finds no identity whose certificate
// lacks the extended key usage or the key usage, or has them without
// codeSigning or digitalSignature. The code would not be valid, either, except
// with contentCommitment instead of digitalSignature.
bool isCodeSigningCertificate(const x509::Certificate &leaf) {
  return leaf.extendedKeyUsages.count(OIDCodeSigning) != 0 &&
         (leaf.keyUsage & x509::KeyUsageDigitalSignature) != 0;
}

// Whether the verification accepts a new CMS signature. It would not with a
// time-stamp and an issuer that has expired, for example.
bool checkFinishedCMS(const std::vector<util::Bytes> &codeDirectories,
                      const util::Bytes &der, std::string &error) {
  std::vector<blob::Entry> entries = {
      {signature::SlotCodeDirectory, codeDirectories.front()}};

  for (size_t i = 1; i < codeDirectories.size(); ++i)
    entries.push_back(
        {static_cast<uint32_t>(signature::SlotAlternateCodeDirectories + i -
                               1),
         codeDirectories[i]});

  entries.push_back({signature::SlotSignature,
                     blob::make(blob::MagicBlobWrapper, der)});
  const util::Bytes superBlob =
      blob::makeSuperBlob(blob::MagicEmbeddedSignature, entries);
  signature::EmbeddedSignature embedded;
  cms::SignedData data;
  std::string reason;

  if (signature::parseEmbeddedSignature(superBlob.data(), superBlob.size(),
                                        embedded, reason) &&
      verify::checkCMS(embedded, data, reason) == verify::VALID)
    return true;

  error = "the new signature would not be valid: " + reason;
  return false;
}

} // unnamed namespace

LookupPolicy getLookupPolicy() {
  LookupPolicy policy;
  policy.passwordVariable = "OSXCROSS_CODESIGN_PASSWORD";
  policy.passwordFileVariable = "OSXCROSS_CODESIGN_PASSWORD_FILE";
  policy.isEligible = isCodeSigningCertificate;
  policy.ineligibleMessage = "the certificate is not for code signing";
  policy.chain = verify::getChainPolicy();
  return policy;
}

std::string makeDesignatedRequirement(
    const std::string &identifier,
    const std::vector<x509::Certificate> &chain) {
  // After DRMaker in Apple's libsecurity_codesigning (drmaker.cpp).
  const std::string start = "identifier " + quote(identifier);
  const x509::Certificate &leaf = chain.front();
  const bool apple = requirements::isAppleRoot(chain.back().der);

  if (apple) {
    // A leaf, an intermediate with the marker of its kind, and the root.
    const bool threeCertificates = chain.size() == 3;

    if (threeCertificates && chain[1].extensions.count(OIDWWDRCA))
      return start + " and anchor apple generic and certificate "
                     "leaf[subject.CN] = " +
             quote(leaf.commonName) + " and certificate 1[field." +
             OIDWWDRCA + "] /* exists */";

    if (threeCertificates && chain[1].extensions.count(OIDDeveloperIDCA)) {
      const auto team = leaf.subject.find("OU");
      return start + " and anchor apple generic and certificate 1[field." +
             OIDDeveloperIDCA + "] /* exists */ and certificate leaf[field." +
             OIDDeveloperIDApplication +
             "] /* exists */ and certificate leaf[subject.OU] = " +
             quote(team == leaf.subject.end() ? std::string()
                                              : team->second);
    }

    return start + " and anchor apple";
  }

  // Otherwise the requirement names the last certificate from the leaf up
  // that has the organization of the leaf, by its hash; the root if all
  // have it.
  size_t slot = 0;
  const auto organization = leaf.subject.find("O");

  if (organization != leaf.subject.end()) {
    while (slot + 1 < chain.size()) {
      const auto other = chain[slot + 1].subject.find("O");

      if (other == chain[slot + 1].subject.end() ||
          other->second != organization->second)
        break;

      ++slot;
    }
  }

  const bool root =
      organization != leaf.subject.end() && slot + 1 == chain.size();
  const std::string position = root        ? "root"
                               : slot == 0 ? "leaf"
                                           : std::to_string(slot);
  return start + " and certificate " + position + " = H\"" +
         util::toHex(crypto::hash(crypto::SHA1, chain[slot].der)) + "\"";
}

const char *const DefaultTimestampURL = "http://timestamp.apple.com/ts01";

bool isTimestampedByDefault(const std::vector<x509::Certificate> &chain) {
  return !chain.empty() &&
         chain.front().extensions.count(OIDDeveloperIDApplication);
}

bool getTimestampToken(const http::URL &url, const util::Bytes &signature,
                       double timeoutSeconds, util::Bytes &token,
                       std::string &error) {
  // The messages of Apple's Security framework (SecBase.h). The cases
  // that were measured with Apple's codesign on macOS 26 are marked.
  static const char *const NotAvailable =
      "The timestamp service is not available.";
  static const char *const Rejected = "A timestamp transaction was rejected.";
  static const char *const NotValid = "The timestamp was not valid.";
  std::string detail;

  // DigiCert and Sectigo refuse a request that names the policy.
  http::URL apple;
  http::parseURL(DefaultTimestampURL, apple);
  const bool withPolicy = url.host == apple.host;

  switch (cms::requestTimestamp(url, crypto::SHA256, signature,
                                timeoutSeconds, token, detail, withPolicy,
                                &tls::getConnector())) {
  case cms::TIMESTAMP_OK:
    return true;
  case cms::TIMESTAMP_NO_RANDOM:
    error = "cannot get random numbers";
    return false;
  case cms::TIMESTAMP_TIMED_OUT: // measured
    error = "A timestamp was expected but was not found.";
    return false;
  // Measured: unknown host, refused, closed, HTTP 404 and 500, an HTML
  // page and garbage with 200.
  case cms::TIMESTAMP_UNAVAILABLE:
    error = NotAvailable;

    if (url.secure && !detail.empty())
      error += " (" + detail + ")";

    return false;
  case cms::TIMESTAMP_UNKNOWN_STATUS:
  case cms::TIMESTAMP_TOKEN_MALFORMED:
  case cms::TIMESTAMP_TOKEN_BAD_SIGNATURE: // measured
    error = NotAvailable;
    return false;
  case cms::TIMESTAMP_REJECTED: // measured
  case cms::TIMESTAMP_TOKEN_WRONG_NONCE: // measured
    error = Rejected;
    return false;
  case cms::TIMESTAMP_WAITING: // measured
    error = "A timestamp transaction is waiting.";
    return false;
  case cms::TIMESTAMP_REVOCATION_WARNING:
    error = "A timestamp authority revocation warning was issued.";
    return false;
  case cms::TIMESTAMP_REVOCATION_NOTIFICATION:
    error = "A timestamp authority revocation notification was issued.";
    return false;
  case cms::TIMESTAMP_NO_TOKEN: // measured
    error = "The timestamp data submitted has the wrong format.";
    return false;
  // Measured with a root that macOS does not trust; codesign does not
  // check the trust of roots.
  case cms::TIMESTAMP_TOKEN_UNTRUSTED:
    error = "The timestamp was not trusted.";
    return false;
  case cms::TIMESTAMP_TOKEN_BAD_TIME:
  case cms::TIMESTAMP_TOKEN_BAD_ALGORITHM:
  case cms::TIMESTAMP_TOKEN_WRONG_IMPRINT: // measured
    error = NotValid;
    return false;
  }

  error = NotAvailable;
  return false;
}

CertificateSigner::CertificateSigner(const x509::Identity &identity,
                                     int64_t signingTime,
                                     const http::URL *timestampURL)
    : identity(identity), signingTime(signingTime),
      hasTimestampURL(timestampURL != nullptr),
      timestampURL(timestampURL ? *timestampURL : http::URL()) {}

std::string CertificateSigner::getTeamID() const {
  // Apple's codesign takes the team ID only from Apple's developer
  // certificates.
  const auto team = identity.chain.front().subject.find("OU");
  return team == identity.chain.front().subject.end() ||
                 !verify::isAppleDeveloperChain(identity.chain)
             ? std::string()
             : team->second;
}

bool CertificateSigner::getDesignatedRequirement(
    const std::string &identifier, util::Bytes &set,
    std::string &error) const {
  util::Bytes requirement;

  if (!requirements::compileExpression(
          makeDesignatedRequirement(identifier, identity.chain), requirement,
          error, /*escapedBackslash=*/true)) {
    error = "cannot make the designated requirement: " + error;
    return false;
  }

  set = blob::makeSuperBlob(blob::MagicRequirements,
                            {{requirements::TypeDesignated, requirement}});
  return true;
}

bool CertificateSigner::sign(const std::vector<util::Bytes> &codeDirectories,
                             const std::vector<uint8_t> &hashTypes,
                             util::Bytes &der, std::string &error) const {
  std::vector<cms::CodeDirectoryHash> hashes;

  for (size_t i = 0; i < codeDirectories.size(); ++i)
    hashes.push_back(cms::CodeDirectoryHash{
        hashTypes[i],
        crypto::hash(signature::getHashAlgorithm(hashTypes[i]),
                     codeDirectories[i])});

  cms::Timestamper timestamper;

  if (hasTimestampURL) {
    const http::URL &url = timestampURL;
    timestamper = [&url](const util::Bytes &signature, util::Bytes &token,
                         std::string &message) {
      return getTimestampToken(url, signature, TimestampTimeoutSeconds, token,
                               message);
    };
  }

  return cms::sign(identity, codeDirectories.front(), hashes, signingTime,
                   der, error, timestamper) &&
         checkFinishedCMS(codeDirectories, der, error);
}

} // namespace identity
