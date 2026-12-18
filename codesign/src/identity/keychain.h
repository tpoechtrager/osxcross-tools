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

#ifndef OSXCROSS_CODESIGN_IDENTITY_KEYCHAIN_H
#define OSXCROSS_CODESIGN_IDENTITY_KEYCHAIN_H

// Finding the identity that -s names, as Apple's codesign finds it in the
// keychains of macOS.
//
// Here a keychain is a file or a directory. A file is PEM (private keys
// and certificates), PKCS#12 or a certificate in DER. A directory holds
// such files, with the extensions .p12, .pfx, .pem, .cer, .crt, .der or
// .key; the others are ignored. --keychain names the keychains; without
// it, codesign searches the directory of getDefaultKeychain(), the
// counterpart of the keychain search list of macOS.

#include <string>
#include <vector>

#include "common/crypto/x509/x509.h"

namespace identity {

// $XDG_CONFIG_HOME/osxcross/keychains, or ~/.config/osxcross/keychains if
// XDG_CONFIG_HOME is not set (or not an absolute path); empty if HOME is
// not set either.
std::string getDefaultKeychain();

// The identity of -s:
// - an existing file with exactly one identity (extension), or
// - the identity in the keychains whose certificate has this SHA-1 (40
//   hexadecimal digits) or whose common name contains 'name', ignoring
//   case. Certificates outside of their validity period are left out;
//   Apple's codesign leaves out those that have expired.
// Private keys and certificates of all files of the keychains are
// combined, so that a key, its certificate and the issuers may be in
// separate files. 'keychains' empty means the default keychain.
//
// PKCS#12 files with a password are opened only if the other files have
// no match. Read the password from the configured file or environment
// variable, or prompt at the terminal.
bool findIdentity(const std::string &name,
                  const std::vector<std::string> &keychains,
                  x509::Identity &identity, std::string &error);

} // namespace identity

#endif // OSXCROSS_CODESIGN_IDENTITY_KEYCHAIN_H
