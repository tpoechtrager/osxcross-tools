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

#include <ctime>

#include "common/codesign/blob/blob.h"
#include "common/crypto/cms/timestamp-client.h"
#include "common/crypto/crypto.h"
#include "common/crypto/trust/chain.h"
#include "common/codesign/signature/code-directory.h"
#include "common/codesign/signature/slots.h"
#include "common/codesign/verify/directory.h"

namespace identity {

namespace {

const char *const OIDDeveloperIDCA = "1.2.840.113635.100.6.2.6";
const char *const OIDDeveloperIDApplication = "1.2.840.113635.100.6.1.13";
const char *const OIDAppleCertificateExtensions = "1.2.840.113635.100.6.1";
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

std::vector<requirements::Certificate> convertChain(
    const std::vector<x509::Certificate> &chain) {
  std::vector<requirements::Certificate> result;

  for (const x509::Certificate &certificate : chain) {
    requirements::Certificate entry;
    entry.der = certificate.der;
    entry.subject = certificate.subject;
    entry.extensions = certificate.extensions;
    entry.extensionTexts = certificate.extensionTexts;
    entry.policies = certificate.policies;
    result.push_back(entry);
  }

  return result;
}

// A chain of a development, distribution or Developer ID certificate of
// Apple, by the requirement of Apple's SecStaticCode::isAppleDeveloperCert.
bool isAppleDeveloperChain(const std::vector<x509::Certificate> &chain) {
  static const char *const Requirement =
      "anchor apple generic and (certificate leaf[field.1.2.840.113635.100.6."
      "1.2] exists or certificate leaf[field.1.2.840.113635.100.6.1.12] "
      "exists or certificate leaf[field.1.2.840.113635.100.6.1.7] exists or "
      "certificate leaf[field.1.2.840.113635.100.6.1.4] exists or "
      "(certificate 1[field.1.2.840.113635.100.6.2.6] exists and "
      "certificate leaf[field.1.2.840.113635.100.6.1.13] exists))";
  util::Bytes requirement;
  requirements::Context context;
  bool satisfied = false;
  std::string error;
  context.certificates = convertChain(chain);
  return requirements::compileExpression(Requirement, requirement, error) &&
         requirements::evaluate(requirement, context, satisfied, error) &&
         satisfied;
}

// What Apple's codesign on macOS 26 asks of the chain of a signer.
trust::Policy getChainPolicy() {
  trust::Policy policy;
  policy.extendedKeyUsage = OIDCodeSigning;
  policy.requireKeyUsage = true;
  policy.signerKeyUsage =
      x509::KeyUsageDigitalSignature | x509::KeyUsageContentCommitment;
  policy.allowCASigner = true;
  policy.knownExtensionArc = OIDAppleCertificateExtensions;
  policy.ignoreValidity = true;
  return policy;
}

// Measured with codesign on macOS 26: it finds no identity whose certificate
// lacks the extended key usage or the key usage, or has them without
// codeSigning or digitalSignature. The code would not be valid, either, except
// with contentCommitment instead of digitalSignature.
bool isCodeSigningCertificate(const x509::Certificate &leaf) {
  return leaf.extendedKeyUsages.count(OIDCodeSigning) != 0 &&
         (leaf.keyUsage & x509::KeyUsageDigitalSignature) != 0;
}

// Checks the chain of the signer as Apple's codesign does on macOS 26 and
// replaces 'data.chain' with the accepted one.
verify::Status checkChain(const signature::EmbeddedSignature &embedded,
                          cms::SignedData &data, std::string &error,
                          const RootPredicate &isAppleRoot) {
  trust::Policy trustPolicy = getChainPolicy();

  // The root only says who signed, so the one of the signature will do.
  std::vector<util::Bytes> anchors;

  for (const x509::Certificate &certificate : data.certificates) {
    if (certificate.issuer == certificate.subjectName)
      anchors.push_back(certificate.der);
  }

  if (anchors.empty()) {
    error = "the root certificate is not in the CMS signature";
    return verify::UNTRUSTED;
  }

  std::vector<x509::Certificate> path;

  if (!trust::verifyChain(data.chain.front(), data.certificates, anchors,
                          trustPolicy, path, error))
    return verify::UNTRUSTED;

  // Without a time-stamp nobody knows when the code was signed. An expired
  // certificate then only counts if the signature asks for it.
  const bool forceExpiration =
      verify::getBestDirectory(embedded).flags &
      signature::FlagForceExpiration;
  // Not data.timestamp, which is 0 for the start of 1970, too.
  const bool hasTimestamp = !data.timestampChain.empty();

  if (hasTimestamp || forceExpiration) {
    trustPolicy.ignoreValidity = false;
    trustPolicy.time = hasTimestamp ? data.timestamp : time(nullptr);

    if (!trust::verifyChain(data.chain.front(), data.certificates, anchors,
                            trustPolicy, path, error))
      return verify::EXPIRED;
  }

  if (hasTimestamp &&
      !isAcceptedAuthority(path, data.timestampChain, isAppleRoot)) {
    error = "the time-stamp of code signed under Apple's root is from another "
            "authority";
    return verify::UNTRUSTED;
  }

  data.chain = path;
  return verify::VALID;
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
      checkCMS(embedded, data, reason) == verify::VALID)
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
  policy.chain = getChainPolicy();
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
                                timeoutSeconds, token, detail, withPolicy)) {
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
                 !isAppleDeveloperChain(identity.chain)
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

bool isAcceptedAuthority(
    const std::vector<x509::Certificate> &chain,
    const std::vector<x509::Certificate> &timestampChain,
    const RootPredicate &isAppleRoot) {
  return !isAppleRoot(chain.back().der) ||
         isAppleRoot(timestampChain.back().der);
}

verify::Status checkCMS(const signature::EmbeddedSignature &embedded,
                        cms::SignedData &data, std::string &error,
                        const RootPredicate &isAppleRoot) {
  const util::Bytes der = embedded.getCMS();

  if (der.empty()) {
    error = "code has no CMS signature";
    return verify::INVALID;
  }

  if (!cms::verify(der, embedded.directoryBlobs.front(), data, error))
    return verify::INVALID;

  if (!data.detached) {
    error = "the CMS signature contains data";
    return verify::INVALID;
  }

  std::vector<cms::CodeDirectoryHash> hashes;

  for (size_t i = 0; i < embedded.directories.size(); ++i) {
    const uint8_t type = embedded.directories[i].hashType;
    hashes.push_back(cms::CodeDirectoryHash{
        type, crypto::hash(signature::getHashAlgorithm(type),
                           embedded.directoryBlobs[i])});
  }

  if (!cms::checkCDHashes(data, hashes)) {
    error = "the CDHashes of the CMS signature do not match";
    return verify::INVALID;
  }

  // Old signatures have no CDHashes. The other CodeDirectories are then not
  // signed, so they must not say anything that the first one does not.
  if (!data.hasCDHashes && !data.hasCDHashes2) {
    const signature::CodeDirectory &primary = embedded.getPrimary();

    for (const signature::CodeDirectory &directory : embedded.directories) {
      if (directory.flags != primary.flags ||
          directory.platform != primary.platform) {
        error = "an alternate CodeDirectory is not signed";
        return verify::INVALID;
      }
    }
  }

  const verify::Status status =
      checkChain(embedded, data, error, isAppleRoot);

  if (status != verify::VALID)
    return status;

  // Apple's codesign compares the team ID only with the organizational
  // unit of Apple's developer certificates.
  const std::string &teamID = embedded.getPrimary().teamID;
  const auto team = data.chain.front().subject.find("OU");

  if (!teamID.empty() && team != data.chain.front().subject.end() &&
      team->second != teamID && isAppleDeveloperChain(data.chain)) {
    error = "the team ID does not match the certificate";
    return verify::INVALID;
  }

  return verify::VALID;
}

verify::Status verifyCMS(const signature::EmbeddedSignature &embedded,
                         std::vector<requirements::Certificate> &certificates,
                         std::string &error) {
  cms::SignedData data;
  const verify::Status status = checkCMS(embedded, data, error);

  if (status == verify::VALID)
    certificates = convertChain(data.chain);

  return status;
}

} // namespace identity
