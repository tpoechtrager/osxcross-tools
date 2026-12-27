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

#include "common/crypto/identity/installer.h"

#include "common/base/platform/platform.h"
#include "common/base/util/text.h"

namespace identity {

namespace {

// The extended key usages of the installer signing certificates: Developer
// ID Installer and the installer of the Mac App Store.
bool isInstallerCertificate(const x509::Certificate &leaf) {
  return leaf.extendedKeyUsages.count("1.2.840.113635.100.4.13") != 0 ||
         leaf.extendedKeyUsages.count("1.2.840.113635.100.4.9") != 0;
}

LookupPolicy getPolicy(const InstallerRequest &request,
                       std::vector<std::string> &filesRead) {
  LookupPolicy policy;
  policy.filesRead = &filesRead;

  if (request.passwordVariable)
    policy.passwordVariable = request.passwordVariable;

  if (request.passwordFileVariable)
    policy.passwordFileVariable = request.passwordFileVariable;


  policy.isEligible = isInstallerCertificate;
  policy.ineligibleMessage = "the identity is not an installer identity";
  return policy;
}

// Appends the certificates that --cert names to the chain of the identity, as
// far as it does not have them already.
bool addCertificates(const InstallerRequest &request,
                     const std::vector<std::string> &keychains,
                     x509::Identity &identity,
                     std::vector<std::string> &filesRead, std::string &error) {
  std::vector<x509::Certificate> found;

  for (const std::string &name : request.certificates) {
    bool inChain = false;

    for (const x509::Certificate &certificate : identity.chain)
      inChain = inChain || util::asciiLower(certificate.commonName) ==
                               util::asciiLower(name);

    if (!inChain && !findCertificates(name, keychains,
                                      getPolicy(request, filesRead), found,
                                      error))
      return false;
  }

  for (const x509::Certificate &certificate : found) {
    bool present = false;

    for (const x509::Certificate &other : identity.chain)
      present = present || other.der == certificate.der;

    if (!present)
      identity.chain.push_back(certificate);
  }

  return true;
}

} // unnamed namespace

bool findInstallerIdentity(const InstallerRequest &request,
                           InstallerIdentity &result, std::string &error) {
  std::vector<std::string> keychains;

  for (const std::string &path : request.keychains)
    keychains.push_back(platform::normalizePath(path));

  result.filesRead.clear();

  if (!findIdentity(request.name, keychains,
                    getPolicy(request, result.filesRead), result.identity,
                    error, &result.keychain)) {
    // The lookup says why: a missing identity has Apple's message.
    if (error == request.name + ": no identity found") {
      error = "Could not find appropriate signing identity for \xe2\x80\x9c" +
              request.name + "\xe2\x80\x9d";

      if (!request.keychains.empty())
        error += " in keychain at \xe2\x80\x9c" + request.keychains.back() +
                 "\xe2\x80\x9d";

      error += ".";
    }

    return false;
  }

  return addCertificates(request, keychains, result.identity, result.filesRead,
                         error);
}

} // namespace identity
