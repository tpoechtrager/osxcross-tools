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

#ifndef OSXCROSS_COMMON_CRYPTO_X509_PKCS12_H
#define OSXCROSS_COMMON_CRYPTO_X509_PKCS12_H

// Reading PKCS#12 files (RFC 7292) and encrypted private keys of PEM files
// with the block ciphers and key derivations of common/crypto/, so that
// every backend reads them.
//
// Supported are the schemes that OpenSSL 3 and macOS write: PBES2 (RFC
// 8018) with PBKDF2 and AES or triple DES, the PKCS#12 schemes with
// triple DES and RC2 (RFC 7292, appendix C), the HMAC of RFC 7292 and
// PBMAC1 (RFC 9579), and files without MAC or without encryption. Files
// protected with public keys are not.

#include <cstdint>
#include <string>
#include <vector>

#include "common/base/util/bytes.h"

namespace x509 {

enum PKCS12Status {
  PKCS12_OK,
  PKCS12_WRONG_PASSWORD, // or a file changed so that its MAC fails
  PKCS12_INVALID
};

// Reads the private keys as PKCS#8 PrivateKeyInfo (DER) and the X.509
// certificates (DER) in the order of the file. 'password' is UTF-8; an
// empty one also opens files whose password is encoded as an empty
// BMPString. 'error' is set unless the result is PKCS12_OK.
PKCS12Status readPKCS12(const util::Bytes &file, const std::string &password,
                        std::vector<util::Bytes> &privateKeys,
                        std::vector<util::Bytes> &certificates,
                        std::string &error);

// The iterations that the key derivations of one file may take together.
const int64_t MaxKeyIterations = 20000000;

// Decrypts an EncryptedPrivateKeyInfo in DER (RFC 5958, 3; the PEM block
// "ENCRYPTED PRIVATE KEY") to the PrivateKeyInfo, with the schemes of the
// keys in PKCS#12 files. 'budget' starts at MaxKeyIterations and is shared by
// the keys of a file.
PKCS12Status decryptPrivateKey(const util::Bytes &info,
                               const std::string &password, int64_t &budget,
                               util::Bytes &key, std::string &error);

// Decrypts a PEM key in the old form of OpenSSL, "Proc-Type: 4,ENCRYPTED",
// with the value of its DEK-Info header such as "AES-256-CBC,<IV in hex>".
// The ciphers are AES-128, AES-192, AES-256 and three-key triple DES.
PKCS12Status decryptTraditionalKey(const std::string &dekInfo,
                                   const util::Bytes &data,
                                   const std::string &password,
                                   util::Bytes &key, std::string &error);

} // namespace x509

#endif // OSXCROSS_COMMON_CRYPTO_X509_PKCS12_H
