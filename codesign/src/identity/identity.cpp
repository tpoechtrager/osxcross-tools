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

#include <cstdlib>
#include <ctime>

#include "common/codesign/blob/blob.h"
#include "common/crypto/cms/cms.h"
#include "common/base/platform/platform.h"
#include "common/crypto/crypto.h"
#include "common/codesign/signature/code-directory.h"

namespace identity {

namespace {

const char *const OIDDeveloperIDCA = "1.2.840.113635.100.6.2.6";
const char *const OIDDeveloperIDApplication = "1.2.840.113635.100.6.1.13";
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

} // unnamed namespace

LookupPolicy getLookupPolicy() {
  LookupPolicy policy;
  policy.passwordVariable = "OSXCROSS_CODESIGN_PASSWORD";
  policy.passwordFileVariable = "OSXCROSS_CODESIGN_PASSWORD_FILE";
  return policy;
}

std::string makeDesignatedRequirement(
    const std::string &identifier,
    const std::vector<x509::Certificate> &chain) {
  // After DRMaker in Apple's libsecurity_codesigning (drmaker.cpp).
  const std::string start = "identifier " + quote(identifier);
  const x509::Certificate &leaf = chain.front();
  const bool apple =
      util::toHex(crypto::hash(crypto::SHA1, chain.back().der)) ==
      requirements::AppleRootCASHA1;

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

  util::Bytes nonce(8);

  if (!platform::getRandomBytes(nonce.data(), nonce.size())) {
    error = "cannot get random numbers";
    return false;
  }

  http::Response response;
  std::string detail;

  switch (http::post(url, "application/timestamp-query",
                     cms::makeTimestampRequest(signature, nonce),
                     timeoutSeconds, response, detail)) {
  case http::POST_OK:
    break;
  case http::POST_TIMED_OUT: // measured
    error = "A timestamp was expected but was not found.";
    return false;
  case http::POST_FAILED: // measured: unknown host, refused, closed
    error = NotAvailable;
    return false;
  }

  int64_t status = 0;

  // Measured: HTTP 404 and 500, an HTML page and garbage with 200.
  if (response.status != 200 ||
      !cms::parseTimestampResponse(response.body, status, token)) {
    error = NotAvailable;
    return false;
  }

  // PKIStatus (RFC 3161, 2.4.2): 0 granted, 1 grantedWithMods.
  switch (status) {
  case 0:
  case 1:
    break;
  case 2: // measured
    error = Rejected;
    return false;
  case 3: // measured
    error = "A timestamp transaction is waiting.";
    return false;
  case 4:
    error = "A timestamp authority revocation warning was issued.";
    return false;
  case 5:
    error = "A timestamp authority revocation notification was issued.";
    return false;
  default:
    error = NotAvailable;
    return false;
  }

  if (token.empty()) { // measured
    error = "The timestamp data submitted has the wrong format.";
    return false;
  }

  cms::TimestampToken checked;

  switch (cms::verifyTimestampToken(token, signature, nonce, checked,
                                    detail)) {
  case cms::TIMESTAMP_VALID:
    return true;
  case cms::TIMESTAMP_MALFORMED:
  case cms::TIMESTAMP_BAD_SIGNATURE: // measured
    error = NotAvailable;
    return false;
  // Measured with a root that macOS does not trust; codesign does not
  // check the trust of roots.
  case cms::TIMESTAMP_UNTRUSTED:
    error = "The timestamp was not trusted.";
    return false;
  case cms::TIMESTAMP_WRONG_NONCE: // measured
    error = Rejected;
    return false;
  case cms::TIMESTAMP_BAD_TIME:
  case cms::TIMESTAMP_BAD_ALGORITHM:
  case cms::TIMESTAMP_WRONG_IMPRINT: // measured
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

util::Bytes CertificateSigner::getDesignatedRequirement(
    const std::string &identifier) const {
  util::Bytes requirement;
  std::string error;

  if (!requirements::compileExpression(
          makeDesignatedRequirement(identifier, identity.chain), requirement,
          error))
    return util::Bytes();

  return blob::makeSuperBlob(blob::MagicRequirements,
                             {{requirements::TypeDesignated, requirement}});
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

  if (!hasTimestampURL)
    return cms::sign(identity, codeDirectories.front(), hashes, signingTime,
                     der, error);

  const http::URL &url = timestampURL;
  return cms::sign(identity, codeDirectories.front(), hashes, signingTime,
                   der, error,
                   [&url](const util::Bytes &signature, util::Bytes &token,
                          std::string &message) {
                     return getTimestampToken(url, signature,
                                              TimestampTimeoutSeconds, token,
                                              message);
                   });
}

int64_t getSigningTime() {
  std::string epoch;

  if (platform::getEnvironment("SOURCE_DATE_EPOCH", epoch)) {
    char *end = nullptr;
    const long long value = strtoll(epoch.c_str(), &end, 10);

    if (!epoch.empty() && !*end)
      return value;
  }

  return static_cast<int64_t>(time(nullptr));
}

bool verifyCMS(const signature::EmbeddedSignature &embedded,
               std::string &error) {
  const util::Bytes der = embedded.getCMS();

  if (der.empty()) {
    error = "code has no CMS signature";
    return false;
  }

  cms::SignedData data;

  if (!cms::verify(der, embedded.directoryBlobs.front(), data, error))
    return false;

  if (!data.cdHashes.empty()) {
    if (data.cdHashes.size() != embedded.directories.size()) {
      error = "the CDHashes of the CMS signature do not match";
      return false;
    }

    for (size_t i = 0; i < embedded.directories.size(); ++i) {
      util::Bytes hash = signature::getCDHash(
          embedded.directoryBlobs[i], embedded.directories[i].hashType);
      hash.resize(20);

      if (hash != data.cdHashes[i]) {
        error = "the CDHashes of the CMS signature do not match";
        return false;
      }
    }
  }

  // Apple's codesign compares the team ID only with the organizational
  // unit of Apple's developer certificates.
  const std::string &teamID = embedded.getPrimary().teamID;
  const auto team = data.chain.front().subject.find("OU");

  if (teamID.empty() || team == data.chain.front().subject.end() ||
      team->second == teamID || !isAppleDeveloperChain(data.chain))
    return true;

  error = "the team ID does not match the certificate";
  return false;
}

std::vector<requirements::Certificate> getCertificates(
    const signature::EmbeddedSignature &embedded) {
  cms::SignedData data;
  std::string error;

  if (embedded.getCMS().empty() ||
      !cms::parse(embedded.getCMS(), data, error))
    return std::vector<requirements::Certificate>();

  return convertChain(data.chain);
}

} // namespace identity
