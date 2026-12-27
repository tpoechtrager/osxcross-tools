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

#ifndef OSXCROSS_COMMON_TESTS_HARNESS_OPENSSL_H
#define OSXCROSS_COMMON_TESTS_HARNESS_OPENSSL_H

// The openssl command line tool as an independent reference: it creates
// keys and certificates for the tests and checks what codesign writes. The
// tests that need it are skipped without it.

#include <map>
#include <string>
#include <vector>

#include "common/base/util/bytes.h"
#include "test-framework/process.h"

namespace harness {

// The path of openssl in PATH or in /usr/bin, /usr/local/bin,
// /opt/homebrew/bin, an OpenSSL 3 before another such as the LibreSSL of
// macOS; ends the test as skipped if there is none.
std::string requireOpenSSL();

// Whether that openssl is OpenSSL 3 or later.
bool isOpenSSL3();

// Ends the test as skipped without OpenSSL 3.
void requireOpenSSL3();

// Whether that openssl handles CMS signatures of EC keys as RFC 5753 has it.
// LibreSSL (4.4.0) signs and verifies them with SHA-1, whatever digest the
// SignerInfo names (ec_ameth.c makes SHA-1 the mandatory digest of EC keys).
bool hasCMSWithECKeys();

// Runs openssl with the arguments in the working directory ut::tmpDir().
// Ends the test with a failure unless it exits with 0. "-legacy" is left out
// without OpenSSL 3: it is the default of LibreSSL's pkcs12.
ut::RunResult runOpenSSL(const std::vector<std::string> &args,
                         const std::string &stdinText = std::string());

// The fields that "openssl pkey -text -noout" prints for a private key:
// "modulus", "privateExponent", "priv", "pub", ... as bytes, and
// "publicExponent" as bytes, too. Ends the test with a failure if the
// output cannot be read.
std::map<std::string, util::Bytes> readKeyFields(const std::string &keyPath);

// Writes a new private key in PEM (PKCS#8) to ut::tmpDir()/name and returns
// its path: "rsa:<bits>", "ec:P-256" or "ec:P-384".
std::string generateKey(const std::string &type, const std::string &name);

} // namespace harness

#endif // OSXCROSS_COMMON_TESTS_HARNESS_OPENSSL_H
