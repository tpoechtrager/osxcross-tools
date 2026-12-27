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

#ifndef OSXCROSS_COMMON_CRYPTO_IDENTITY_LOOKUP_H
#define OSXCROSS_COMMON_CRYPTO_IDENTITY_LOOKUP_H

// Finding the signing identity that a tool's --sign option names, as Apple's
// codesign and productsign find it in the keychains of macOS.
//
// Here a keychain is a file or a directory. A file is PEM (private keys and
// certificates), PKCS#12 or a certificate in DER. A directory holds such
// files, with the extensions .p12, .pfx, .pem, .cer, .crt, .der or .key; the
// others are ignored. The tool names the keychains; without any, the lookup
// searches the directory of getDefaultKeychain(), the counterpart of the
// keychain search list of macOS.

#include <functional>
#include <string>
#include <vector>

#include "common/crypto/identity/apple-certificates.h"
#include "common/crypto/trust/chain.h"
#include "common/crypto/x509/x509.h"

namespace identity {

// What differs between the tools that look up an identity.
struct LookupPolicy {
  LookupPolicy()
      : isEligible(nullptr), builtinIntermediates(getAppleIntermediates()),
        builtinRoots(getAppleRoots()) {
    chain.allowCASigner = true;
    chain.knownExtensionArc = "1.2.840.113635.100.6.1";
  }

  // The environment variables for the password of a PKCS#12 file: the
  // password itself and the file that has it. Both are named in messages.
  std::string passwordVariable;
  std::string passwordFileVariable;

  // Decides whether a leaf certificate may be selected at all. Applied to
  // every candidate before the match is decided, so that a certificate of
  // another kind never makes a name ambiguous. Empty: every certificate.
  std::function<bool(const x509::Certificate &leaf)> isEligible;

  // The message for a file whose one identity is not eligible, such as
  // "the identity is not an installer identity".
  std::string ineligibleMessage;

  // What the chain of the identity must satisfy, besides that it is complete
  // and that each certificate is signed by the next one. The default accepts
  // a self-signed certificate and Apple's extensions. The validity is up to
  // findIdentity().
  trust::Policy chain;

  // Certificates in DER that complete a chain whose issuers the files do
  // not have: Apple's (apple-certificates.h), other ones in tests. One is
  // used only for a name that no certificate of the files has, and only if
  // it has the key identifier that the certificate below names and has
  // signed it.
  std::vector<util::Bytes> builtinIntermediates;
  std::vector<util::Bytes> builtinRoots;

  // If given, gets the path of every file that a lookup reads, the password
  // file too, and of every keychain directory.
  std::vector<std::string> *filesRead = nullptr;
};

// $XDG_CONFIG_HOME/osxcross/keychains, or ~/.config/osxcross/keychains if
// XDG_CONFIG_HOME is not set (or not an absolute path); empty if HOME is
// not set either.
std::string getDefaultKeychain();

// The identity that 'name' selects:
// - an existing file with exactly one identity (extension), whose certificate
//   must be valid now, or
// - the identity in the keychains whose certificate has this SHA-1 (40
//   hexadecimal digits) or whose common name contains 'name', ignoring
//   case. Certificates outside of their validity period and those that
//   the policy does not accept are left out; Apple's tools leave out
//   those that have expired. An empty name selects nothing. Of several
//   matches, those whose common name is 'name' win, as written and else
//   ignoring case.
// The chain of the identity ends with a self-signed certificate; that an
// issuer is missing, also among the built-in certificates, is an error.
// Issuers that have expired are only used without others that are valid, as
// Apple's codesign does.
// Private keys and certificates of all files of the keychains are
// combined, so that a key, its certificate and the issuers may be in
// separate files. 'keychains' empty means the default keychain.
//
// 'source', if given, gets the keychain that has the identity (the file for
// a direct file), as it was named.
//
// PKCS#12 files with a password and PEM files with encrypted keys are opened
// only if the other files have no match: first those that show a certificate
// of the name, then those that show none, then the others, each only if the
// ones before gave no match. One that cannot be opened is an error only if no
// other file has the identity. The password comes from the file or the
// environment variable of the policy, or is asked at the terminal.
bool findIdentity(const std::string &name,
                  const std::vector<std::string> &keychains,
                  const LookupPolicy &policy, x509::Identity &identity,
                  std::string &error, std::string *source = nullptr);

// The certificates whose common name is 'name', ignoring case, for those that
// a signature shall contain besides the chain of the signer. They come from the
// files of the keychains, as for findIdentity(), and only if no file has the
// name from the built-in certificates of the policy. Files with a password are
// opened if the others do not have the name. Of certificates that are valid now
// and others, only the valid ones are taken. 'found' is extended; no
// certificate of the name is an error.
bool findCertificates(const std::string &name,
                      const std::vector<std::string> &keychains,
                      const LookupPolicy &policy,
                      std::vector<x509::Certificate> &found,
                      std::string &error);

} // namespace identity

#endif // OSXCROSS_COMMON_CRYPTO_IDENTITY_LOOKUP_H
