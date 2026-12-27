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
#include <iterator>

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

std::string findOverridingFlag(const std::vector<std::string> &flags) {
  // The long names of codesign that change what is signed, or the action.
  static const char *const Long[] = {
      "detached",          "display",           "entitlements",
      "file-list",         "force-library-entitlements",
      "identifier",        "prefix",            "preserve-metadata",
      "remove-signature",  "sign",              "validate-constraint",
      "verify",
  };
  // Those whose value is the next argument.
  static const char *const WithValue[] = {
      "architecture",   "bundle-version", "digest-algorithm",
      "keychain",       "launch-constraint-parent",
      "launch-constraint-responsible",    "launch-constraint-self",
      "library-constraint",               "options",
      "pagesize",       "requirements",   "runtime-version",
      "test-requirement",
  };

  for (size_t i = 0; i < flags.size(); ++i) {
    const std::string &flag = flags[i];

    if (util::startsWith(flag, "--") && flag.size() > 2) {
      const std::string name = flag.substr(2, flag.find('=') - 2);

      // codesign takes any abbreviation of a name.
      for (const char *forbidden : Long) {
        if (util::startsWith(forbidden, name) && name != "force" &&
            name != "deep" && name != "der")
          return flag;
      }

      if (flag.find('=') == std::string::npos &&
          std::find(std::begin(WithValue), std::end(WithValue), name) !=
              std::end(WithValue))
        ++i;
    } else if (flag.size() > 1 && flag[0] == '-') {
      // A group of short options; the value of one with a value is the rest
      // or the next argument.
      for (size_t c = 1; c < flag.size(); ++c) {
        if (std::string("Dsid").find(flag[c]) != std::string::npos)
          return flag;

        if (std::string("aoPrR").find(flag[c]) != std::string::npos) {
          if (c + 1 == flag.size())
            ++i;

          break;
        }
      }
    }
  }

  return std::string();
}

bool resolveIdentity(const IdentityRequest &request, std::string &argument,
                     std::string &fingerprint, std::string &error) {
  const identity::LookupPolicy policy = makePolicy();
  const std::string name =
      request.profile
          ? "provisioning profile '" + request.profile->name + "'"
          : std::string();
  x509::Identity identity;

  // Records the identity that was found.
  const auto take = [&](const std::string &value) {
    const x509::Certificate &leaf = identity.chain.front();
    const auto unit = leaf.subject.find("OU");

    if (!request.team.empty() && unit != leaf.subject.end() &&
        unit->second != request.team) {
      error = "The signing certificate '" + leaf.commonName +
              "' is not of the team " + request.team + ".";
      return false;
    }

    argument = value;
    fingerprint = x509::getFingerprint(leaf);
    return true;
  };

  if (util::isRegularFile(request.selector)) {
    if (!identity::findIdentity(request.selector, request.keychains, policy,
                                identity, error))
      return false;

    if (request.profile &&
        !hasCertificate(*request.profile, identity.chain.front())) {
      error = "The " + name + " doesn't include the signing certificate of " +
              request.selector + ".";
      return false;
    }

    return take(request.selector);
  }

  if (!request.profile) {
    if (!identity::findIdentity(request.selector, request.keychains, policy,
                                identity, error))
      return false;

    return take(x509::getFingerprint(identity.chain.front()));
  }

  const std::vector<x509::Certificate> candidates = getCandidates(request);

  if (candidates.empty()) {
    error = "The " + name + " doesn't include signing certificate '" +
            request.selector + "'.";
    return false;
  }

  std::string problem;

  for (const x509::Certificate &candidate : candidates) {
    const std::string sha1 = x509::getFingerprint(candidate);
    std::string lookupError;

    if (identity::findIdentity(sha1, request.keychains, policy, identity,
                               lookupError))
      return take(sha1);

    // Such as a password that does not open a file.
    if (lookupError != sha1 + ": no identity found")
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
