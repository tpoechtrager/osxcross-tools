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

#include <cctype>
#include <cstdlib>
#include <ctime>

#include "cms/cms.h"
#include "crypto/crypto.h"
#include "signature/code-directory.h"
#include "util/file.h"

namespace identity {

namespace {

const char *const OIDDeveloperIDCA = "1.2.840.113635.100.6.2.6";
const char *const OIDDeveloperIDApplication = "1.2.840.113635.100.6.1.13";
const char *const OIDWWDRCA = "1.2.840.113635.100.6.2.1";

std::string toUpper(std::string text) {
  for (char &c : text)
    c = static_cast<char>(toupper(static_cast<unsigned char>(c)));

  return text;
}

std::string quote(const std::string &text) {
  std::string out = "\"";

  for (char c : text) {
    if (c == '"' || c == '\\')
      out += '\\';

    out += c;
  }

  return out + "\"";
}

bool readKeychain(const std::string &path, std::vector<x509::Identity> &all,
                  std::string &error) {
  util::Bytes data;

  if (!util::readFile(path, data)) {
    error = path + ": cannot read the keychain";
    return false;
  }

  const char *password = getenv("OSXCROSS_CODESIGN_PASSWORD");
  x509::KeyFile contents;

  if (x509::readKeyFile(data, password ? password : "", contents, error) !=
      x509::PKCS12_OK) {
    error = path + ": " + error;
    return false;
  }

  const std::vector<x509::Identity> identities =
      x509::buildIdentities(contents);
  all.insert(all.end(), identities.begin(), identities.end());
  return true;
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

bool findIdentity(const std::string &name,
                  const std::vector<std::string> &keychains,
                  x509::Identity &identity, std::string &error) {
  std::vector<x509::Identity> all;

  if (util::isRegularFile(name)) {
    if (!readKeychain(name, all, error))
      return false;

    if (all.size() != 1) {
      error = name + ": the file has " + std::to_string(all.size()) +
              " identities instead of one";
      return false;
    }

    identity = all.front();
    return true;
  }

  std::vector<std::string> files = keychains;

  if (const char *list = getenv("OSXCROSS_CODESIGN_KEYCHAIN")) {
    const std::string text = list;
    size_t start = 0;

    while (start <= text.size()) {
      size_t colon = text.find(':', start);

      if (colon == std::string::npos)
        colon = text.size();

      if (colon > start)
        files.push_back(text.substr(start, colon - start));

      start = colon + 1;
    }
  }

  for (const std::string &file : files) {
    if (!readKeychain(file, all, error))
      return false;
  }

  std::vector<const x509::Identity *> found;

  for (const x509::Identity &candidate : all) {
    const x509::Certificate &leaf = candidate.chain.front();

    if (x509::getFingerprint(leaf) == toUpper(name) ||
        leaf.commonName.find(name) != std::string::npos)
      found.push_back(&candidate);
  }

  if (found.empty()) {
    error = name + ": no identity found";
    return false;
  }

  if (found.size() > 1) {
    error = name + ": ambiguous (matches \"" +
            found[0]->chain.front().commonName + "\" and \"" +
            found[1]->chain.front().commonName + "\")";
    return false;
  }

  identity = *found.front();
  return true;
}

std::string makeDesignatedRequirement(
    const std::string &identifier,
    const std::vector<x509::Certificate> &chain) {
  const std::string start = "identifier " + quote(identifier);
  const x509::Certificate &leaf = chain.front();
  const x509::Certificate &root = chain.back();
  const bool apple = util::toHex(crypto::hash(crypto::SHA1, root.der)) ==
                     requirements::AppleRootCASHA1;

  if (!apple)
    return start + " and certificate root = H\"" +
           util::toHex(crypto::hash(crypto::SHA1, root.der)) + "\"";

  const bool hasIntermediate = chain.size() > 2;
  const x509::Certificate *intermediate =
      hasIntermediate ? &chain[1] : nullptr;

  if (intermediate && intermediate->extensions.count(OIDDeveloperIDCA) &&
      leaf.extensions.count(OIDDeveloperIDApplication)) {
    const auto team = leaf.subject.find("OU");
    return start + " and anchor apple generic and certificate 1[field." +
           OIDDeveloperIDCA + "] /* exists */ and certificate leaf[field." +
           OIDDeveloperIDApplication +
           "] /* exists */ and certificate leaf[subject.OU] = " +
           quote(team == leaf.subject.end() ? std::string() : team->second);
  }

  std::string text = start + " and anchor apple generic and certificate "
                             "leaf[subject.CN] = " +
                     quote(leaf.commonName);

  if (intermediate && intermediate->extensions.count(OIDWWDRCA))
    text += std::string(" and certificate 1[field.") + OIDWWDRCA +
            "] /* exists */";

  return text;
}

CertificateSigner::CertificateSigner(const x509::Identity &identity,
                                     int64_t signingTime)
    : identity(identity), signingTime(signingTime) {}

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

  return requirements::makeSet({{requirements::TypeDesignated, requirement}});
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

  return cms::sign(identity, codeDirectories.front(), hashes, signingTime,
                   der, error);
}

int64_t getSigningTime() {
  if (const char *epoch = getenv("SOURCE_DATE_EPOCH")) {
    char *end = nullptr;
    const long long value = strtoll(epoch, &end, 10);

    if (*epoch && !*end)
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
