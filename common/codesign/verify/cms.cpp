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

#include "common/codesign/verify/cms.h"

#include <ctime>

#include "common/codesign/signature/code-directory.h"
#include "common/codesign/verify/directory.h"
#include "common/crypto/crypto.h"

namespace verify {

namespace {

const char *const OIDAppleCertificateExtensions = "1.2.840.113635.100.6.1";
const char *const OIDCodeSigning = "1.3.6.1.5.5.7.3.3";

// Checks the chain of the signer as Apple's codesign does on macOS 26 and
// replaces 'data.chain' with the accepted one.
Status checkChain(const signature::EmbeddedSignature &embedded,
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
    return UNTRUSTED;
  }

  std::vector<x509::Certificate> path;

  if (!trust::verifyChain(data.chain.front(), data.certificates, anchors,
                          trustPolicy, path, error))
    return UNTRUSTED;

  // Without a time-stamp nobody knows when the code was signed. An expired
  // certificate then only counts if the signature asks for it.
  const bool forceExpiration =
      getBestDirectory(embedded).flags & signature::FlagForceExpiration;
  // Not data.timestamp, which is 0 for the start of 1970, too.
  const bool hasTimestamp = !data.timestampChain.empty();

  if (hasTimestamp || forceExpiration) {
    trustPolicy.ignoreValidity = false;
    trustPolicy.time = hasTimestamp ? data.timestamp : time(nullptr);

    if (!trust::verifyChain(data.chain.front(), data.certificates, anchors,
                            trustPolicy, path, error))
      return EXPIRED;
  }

  if (hasTimestamp &&
      !isAcceptedAuthority(path, data.timestampChain, isAppleRoot)) {
    error = "the time-stamp of code signed under Apple's root is from another "
            "authority";
    return UNTRUSTED;
  }

  data.chain = path;
  return VALID;
}

} // unnamed namespace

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

bool isAcceptedAuthority(
    const std::vector<x509::Certificate> &chain,
    const std::vector<x509::Certificate> &timestampChain,
    const RootPredicate &isAppleRoot) {
  return !isAppleRoot(chain.back().der) ||
         isAppleRoot(timestampChain.back().der);
}

Status checkCMS(const signature::EmbeddedSignature &embedded,
                cms::SignedData &data, std::string &error,
                const RootPredicate &isAppleRoot) {
  const util::Bytes der = embedded.getCMS();

  if (der.empty()) {
    error = "code has no CMS signature";
    return INVALID;
  }

  if (!cms::verify(der, embedded.directoryBlobs.front(), data, error))
    return INVALID;

  if (!data.detached) {
    error = "the CMS signature contains data";
    return INVALID;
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
    return INVALID;
  }

  // Old signatures have no CDHashes. The other CodeDirectories are then not
  // signed, so they must not say anything that the first one does not.
  if (!data.hasCDHashes && !data.hasCDHashes2) {
    const signature::CodeDirectory &primary = embedded.getPrimary();

    for (const signature::CodeDirectory &directory : embedded.directories) {
      if (directory.flags != primary.flags ||
          directory.platform != primary.platform) {
        error = "an alternate CodeDirectory is not signed";
        return INVALID;
      }
    }
  }

  const Status status = checkChain(embedded, data, error, isAppleRoot);

  if (status != VALID)
    return status;

  // Apple's codesign compares the team ID only with the organizational
  // unit of Apple's developer certificates.
  const std::string &teamID = embedded.getPrimary().teamID;
  const auto team = data.chain.front().subject.find("OU");

  if (!teamID.empty() && team != data.chain.front().subject.end() &&
      team->second != teamID && isAppleDeveloperChain(data.chain)) {
    error = "the team ID does not match the certificate";
    return INVALID;
  }

  return VALID;
}

Status verifyCMS(const signature::EmbeddedSignature &embedded,
                 std::vector<requirements::Certificate> &certificates,
                 std::string &error) {
  cms::SignedData data;
  const Status status = checkCMS(embedded, data, error);

  if (status == VALID)
    certificates = convertChain(data.chain);

  return status;
}

} // namespace verify
