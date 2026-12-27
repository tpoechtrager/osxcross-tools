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

#ifndef OSXCROSS_COMMON_CRYPTO_IDENTITY_INSTALLER_H
#define OSXCROSS_COMMON_CRYPTO_IDENTITY_INSTALLER_H

// The identity that signs an installer package, as --sign, --keychain and
// --cert of Apple's installer tools name it.

#include <string>
#include <vector>

#include "common/crypto/identity/lookup.h"

namespace identity {

struct InstallerRequest {
  InstallerRequest()
      : passwordVariable(nullptr), passwordFileVariable(nullptr) {}

  std::string name;                      // of --sign
  std::vector<std::string> keychains;    // of --keychain
  std::vector<std::string> certificates; // of --cert: more for the chain
  // The environment variables of the program for the password of a PKCS#12
  // file (see LookupPolicy).
  const char *passwordVariable;
  const char *passwordFileVariable;
};

struct InstallerIdentity {
  x509::Identity identity; // with the certificates of --cert in its chain
  std::string keychain;    // the keychain or file that has it
  // What the lookup read (see LookupPolicy::filesRead).
  std::vector<std::string> filesRead;
};

// The lookup of findIdentity() for installer certificates only (Developer ID
// Installer and that of the Mac App Store). For a missing identity, 'error'
// is the message of Apple's productsign.
bool findInstallerIdentity(const InstallerRequest &request,
                           InstallerIdentity &result, std::string &error);

} // namespace identity

#endif // OSXCROSS_COMMON_CRYPTO_IDENTITY_INSTALLER_H
