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

#ifndef OSXCROSS_CODESIGN_TESTS_HARNESS_CERTIFICATES_H
#define OSXCROSS_CODESIGN_TESTS_HARNESS_CERTIFICATES_H

// A test PKI made with the openssl tool, shaped like Apple's: a root CA, an
// intermediate with the OID of Apple's Developer ID CA
// (1.2.840.113635.100.6.2.6) and a leaf "Developer ID Application: Test
// (TEAM123456)" with OU=TEAM123456 and the OID of Developer ID
// Application certificates (1.2.840.113635.100.6.1.13).

#include <string>

namespace harness {

struct TestPKI {
  std::string dir;
  std::string rootPEM, intermediatePEM, leafPEM, leafKey;
  // The key and the three certificates in one PEM file, and as PKCS#12
  // with the password "secret".
  std::string identityPEM, identityP12;
};

// Writes the PKI into ut::tmpDir()/<name>. 'keyType' is the type of the
// leaf key: "rsa:2048" or "ec:P-256".
TestPKI makeTestPKI(const std::string &keyType = "rsa:2048",
                    const std::string &name = "pki");

// Runs tests/scripts/mkpki.sh, the PKI with Apple's kinds of developer
// certificates (see there), in ut::tmpDir()/<name> and returns the
// directory: <kind>.pem, <kind>-identity.pem, root.pem, ...
std::string makeApplePKI(const std::string &name = "apple-pki");

} // namespace harness

#endif // OSXCROSS_CODESIGN_TESTS_HARNESS_CERTIFICATES_H
