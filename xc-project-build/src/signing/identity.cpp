/***********************************************************************
 *  OSXCross xc-project-build                                          *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see xc-project-build/COPYING.               *
 ***********************************************************************/

#include "signing/identity.h"

#include <algorithm>

#include "common/base/util/file.h"
#include "common/base/util/text.h"
#include "common/crypto/identity/lookup.h"
#include "common/crypto/identity/purpose.h"
#include "common/crypto/x509/x509.h"

namespace signing {

namespace {

// The purpose that a generic name of an identity stands for.
bool getGenericPurpose(const std::string &selector,
                       identity::Purpose &purpose) {
  static const struct {
    const char *name;
    identity::Purpose purpose;
  } Names[] = {
      {"Apple Development", identity::DEVELOPMENT},
      {"iOS Development", identity::DEVELOPMENT},
      {"iPhone Developer", identity::DEVELOPMENT},
      {"Mac Developer", identity::DEVELOPMENT},
      {"Apple Distribution", identity::DISTRIBUTION},
      {"iOS Distribution", identity::DISTRIBUTION},
      {"iPhone Distribution", identity::DISTRIBUTION},
      {"3rd Party Mac Developer Application", identity::DISTRIBUTION},
      {"Developer ID Application", identity::DEVELOPER_ID},
  };

  for (const auto &entry : Names) {
    if (selector == entry.name) {
      purpose = entry.purpose;
      return true;
    }
  }

  return false;
}

identity::LookupPolicy makePolicy() {
  identity::LookupPolicy policy;
  // The keychains are those of codesign, and so are the passwords.
  policy.passwordVariable = "OSXCROSS_CODESIGN_PASSWORD";
  policy.passwordFileVariable = "OSXCROSS_CODESIGN_PASSWORD_FILE";
  policy.isEligible = identity::isCodeSigningCertificate;
  policy.ineligibleMessage = "the identity is not one for code signing";
  return policy;
}

bool hasCertificate(const profile::Profile &profile,
                    const x509::Certificate &leaf) {
  return std::find(profile.certificates.begin(), profile.certificates.end(),
                   leaf.der) != profile.certificates.end();
}

// The certificates of the profile that the selector names, the newest first.
std::vector<x509::Certificate>
getCandidates(const IdentityRequest &request) {
  identity::Purpose purpose = identity::DEVELOPMENT;
  const bool generic = getGenericPurpose(request.selector, purpose);
  const std::string lower = util::asciiLower(request.selector);
  std::vector<x509::Certificate> found;

  for (const util::Bytes &der : request.profile->certificates) {
    x509::Certificate certificate;
    std::string error;

    if (!x509::parseCertificate(der, certificate, error))
      continue;

    const bool named =
        util::asciiLower(certificate.commonName).find(lower) !=
            std::string::npos ||
        util::asciiLower(x509::getFingerprint(certificate)) == lower;

    if (generic ? identity::hasPurpose(certificate, purpose, request.macOS)
                : named)
      found.push_back(certificate);
  }

  std::sort(found.begin(), found.end(),
            [](const x509::Certificate &a, const x509::Certificate &b) {
              return a.notBefore != b.notBefore ? a.notBefore > b.notBefore
                                                : a.der < b.der;
            });
  return found;
}

} // unnamed namespace

std::vector<std::string>
getKeychains(const std::vector<std::string> &codeSignFlags) {
  std::vector<std::string> keychains;

  for (size_t i = 0; i < codeSignFlags.size(); ++i) {
    const std::string &flag = codeSignFlags[i];

    if (flag == "--keychain" && i + 1 < codeSignFlags.size())
      keychains.push_back(codeSignFlags[++i]);
    else if (util::startsWith(flag, "--keychain="))
      keychains.push_back(flag.substr(11));
  }

  return keychains;
}

bool resolveIdentity(const IdentityRequest &request, std::string &argument,
                     std::string &error) {
  const identity::LookupPolicy policy = makePolicy();
  const std::string name = "provisioning profile '" + request.profile->name +
                           "'";
  x509::Identity identity;

  if (util::isRegularFile(request.selector)) {
    if (!identity::findIdentity(request.selector, request.keychains, policy,
                                identity, error))
      return false;

    if (!hasCertificate(*request.profile, identity.chain.front())) {
      error = "The " + name + " doesn't include the signing certificate of " +
              request.selector + ".";
      return false;
    }

    argument = request.selector;
    return true;
  }

  const std::vector<x509::Certificate> candidates = getCandidates(request);

  if (candidates.empty()) {
    error = "The " + name + " doesn't include signing certificate '" +
            request.selector + "'.";
    return false;
  }

  std::string problem;

  for (const x509::Certificate &candidate : candidates) {
    const std::string fingerprint =
        x509::getFingerprint(candidate);
    std::string lookupError;

    if (identity::findIdentity(fingerprint, request.keychains, policy,
                               identity, lookupError)) {
      argument = fingerprint;
      return true;
    }

    // Such as a password that does not open a file.
    if (lookupError != fingerprint + ": no identity found")
      problem = lookupError;
  }

  error = !problem.empty()
              ? problem
              : "No signing certificate '" + request.selector +
                    "' found: the keychains have no private key for a "
                    "certificate of the " +
                    name + ".";
  return false;
}

} // namespace signing
