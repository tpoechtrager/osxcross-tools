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

#ifndef OSXCROSS_CODESIGN_TESTS_CRYPTO_VECTOR_FILE_H
#define OSXCROSS_CODESIGN_TESTS_CRYPTO_VECTOR_FILE_H

// Reads the test vector files in tests/crypto/vectors/. They have the
// format of the NIST .rsp files: "[section]" lines, "Name = value" lines,
// blank lines and "#" comments (see vectors/convert.py).

#include <map>
#include <string>
#include <vector>

#include "common/util/bytes.h"
#include "common/crypto/crypto.h"

namespace vectorfile {

struct Record {
  std::string file;
  std::string section;
  // The line of the value that completed the record, for failure messages.
  int line;
  std::map<std::string, std::string> values;

  bool has(const std::string &name) const;
  // Ends the test with a failure if the value is missing.
  const std::string &get(const std::string &name) const;
  // The value as hexadecimal bytes; ends the test with a failure if it is
  // missing or not hexadecimal.
  util::Bytes bytes(const std::string &name) const;
  // "file:line [section]" for ut::Context.
  std::string where() const;
};

// The records of tests/crypto/vectors/<name>. A value stays valid until the
// next one with the same name or the next section, and each line with the
// name 'lastName' completes a record with all values that are valid at
// that point. Ends the test with a failure if the file cannot be read.
std::vector<Record> read(const std::string &name,
                         const std::string &lastName);

// SHA1, SHA256 or SHA384 for the names that the files use ("SHA-256",
// "SHA256"); UNKNOWN_HASH_ALGORITHM for others.
crypto::HashAlgorithm parseHashAlgorithm(const std::string &name);

// The digest of 'message' with the hash of 'backend'.
util::Bytes digest(const crypto::Backend &backend,
                   crypto::HashAlgorithm algorithm,
                   const util::Bytes &message);

} // namespace vectorfile

#endif // OSXCROSS_CODESIGN_TESTS_CRYPTO_VECTOR_FILE_H
