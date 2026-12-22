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

#ifndef OSXCROSS_COMMON_TESTS_HARNESS_TIMESTAMPS_H
#define OSXCROSS_COMMON_TESTS_HARNESS_TIMESTAMPS_H

// A time-stamp authority (RFC 3161) of the openssl tool for the tests, made
// by tests/scripts/tsa.py, and a local HTTP service with it. The tests
// that use them are skipped without python3 or openssl.

#include <string>
#include <vector>

#include "common/base/util/bytes.h"

namespace harness {

// Writes the authority into ut::tmpDir()/<name> and returns the
// directory. 'dates' are the notBefore and notAfter of its certificate in
// openssl's format; empty for ten years from now.
std::string makeTestTSA(const std::string &name = "tsa",
                        const std::vector<std::string> &dates =
                            std::vector<std::string>());

// The same with a certificate from an intermediate <name>ca that has the
// marker extension of Apple's time-stamp CA (or 'extension', lines of an
// openssl extension file, instead of it), issued by 'issuer' as for
// makeCertificate().
std::string makeAppleTSA(const std::string &name, const std::string &issuer,
                         const std::string &extension =
                             "1.2.840.113635.100.6.2.9=ASN1:NULL\n");

// A TimeStampToken of the authority in 'tsa' for 'data', hashed with
// 'digest' ("sha256", "sha1", ...) by openssl ts -query. 'certificates'
// asks for the authority's certificate in the token. 'nonce' receives the
// nonce of the request in hexadecimal, as openssl prints it.
util::Bytes makeTimestampToken(const std::string &tsa, const util::Bytes &data,
                               const std::string &digest = "sha256",
                               bool certificates = true,
                               std::string *nonce = nullptr);

// "tsa.py serve" for the authority in 'tsa', on 127.0.0.1 with a free
// port, while the object lives. See tsa.py for the modes.
class TestTSAServer {
public:
  TestTSAServer(const std::string &tsa, const std::string &mode);
  ~TestTSAServer();
  TestTSAServer(const TestTSAServer &) = delete;
  TestTSAServer &operator=(const TestTSAServer &) = delete;

  // "http://127.0.0.1:<port>/ts"
  std::string getURL() const { return url; }

  // The requests so far: "request-<n>.der" in the directory of the
  // authority.
  int getRequestCount() const;

private:
  std::string tsa;
  std::string url;
  int pid;
};

} // namespace harness

#endif // OSXCROSS_COMMON_TESTS_HARNESS_TIMESTAMPS_H
