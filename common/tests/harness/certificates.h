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

#ifndef OSXCROSS_COMMON_TESTS_HARNESS_CERTIFICATES_H
#define OSXCROSS_COMMON_TESTS_HARNESS_CERTIFICATES_H

// A test PKI made with the openssl tool, shaped like Apple's: a root CA, an
// intermediate with the OID of Apple's Developer ID CA
// (1.2.840.113635.100.6.2.6) and a leaf "Developer ID Application: Test
// (TEAM123456)" with OU=TEAM123456 and the OID of Developer ID
// Application certificates (1.2.840.113635.100.6.1.13).

#include <string>
#include <vector>

namespace harness {

// Apple Root CA, from https://www.apple.com/certificateauthority/: the DER
// encoding in base64.
extern const char *const AppleRootCA;

struct TestPKI {
  std::string dir;
  std::string rootPEM, intermediatePEM, leafPEM, leafKey;
  // The key and the three certificates in one PEM file, and as PKCS#12
  // with the password "secret".
  std::string identityPEM, identityP12;
};

// Writes the PKI into ut::tmpDir()/<name>. 'keyType' is the type of the
// leaf key: "rsa:2048", "ec:P-256" or "ec:P-384".
TestPKI makeTestPKI(const std::string &keyType = "rsa:2048",
                    const std::string &name = "pki");

// A second leaf of the PKI: a P-256 key <pki.dir>/<name>.key and the
// certificate <pki.dir>/<name>.pem with the serial 9, issued by the
// intermediate, for "/CN=<commonName>/OU=TEAM123456/O=Test/C=US". 'options'
// go to openssl x509 -req (for example "-days", "30"). Returns
// <pki.dir>/<name>; a second leaf with the same subject and serial as
// another one is a different certificate with another key.
std::string makeLeaf(const TestPKI &pki, const std::string &name,
                     const std::vector<std::string> &options,
                     const std::string &commonName =
                         "Developer ID Application: Test (TEAM123456)");

// A PKCS#12 file of the key and the certificate with the chain of the PKI
// (<pki.dir>/chain.pem) and the password ("" for none).
void writePKCS12(const TestPKI &pki, const std::string &key,
                 const std::string &certificate, const std::string &path,
                 const std::string &password);

// Runs tests/scripts/mkpki.sh, the PKI with Apple's kinds of developer
// certificates (see there), in ut::tmpDir()/<name> and returns the
// directory: <kind>.pem, <kind>-identity.pem, root.pem, ...
std::string makeApplePKI(const std::string &name = "apple-pki");

// Makes ut::tmpDir()/<name>.key ('keyType'), <name>.pem and <name>.der: a
// certificate for "/CN=Test <name>/O=Test" with the extensions 'ext' (the
// text of an openssl extension file), issued by <issuer>.key and
// <issuer>.pem in the same directory, or self-signed if 'issuer' is empty.
// Returns the DER encoding. 'options' go to openssl x509 -req after -days
// (for example "-not_before", "20300101000000Z", from OpenSSL 3.4 on).
std::string makeCertificate(const std::string &name,
                            const std::string &issuer,
                            const std::string &ext,
                            const std::string &days = "3650",
                            const std::vector<std::string> &options =
                                std::vector<std::string>(),
                            const std::string &keyType = "rsa:2048");

} // namespace harness

#endif // OSXCROSS_COMMON_TESTS_HARNESS_CERTIFICATES_H
