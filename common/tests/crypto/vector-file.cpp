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

#include "common/tests/crypto/vector-file.h"

#include "test-framework/files.h"
#include "test-framework/test.h"

namespace vectorfile {

bool Record::has(const std::string &name) const {
  return values.count(name) != 0;
}

const std::string &Record::get(const std::string &name) const {
  std::map<std::string, std::string>::const_iterator it = values.find(name);

  if (it == values.end())
    FAIL(where() + ": no value " + name);

  return it->second;
}

util::Bytes Record::bytes(const std::string &name) const {
  util::Bytes result;
  std::string text = get(name);

  if (text.size() % 2)
    text = "0" + text;

  if (!util::fromHex(text, result))
    FAIL(where() + ": " + name + " is not hexadecimal");

  return result;
}

std::string Record::where() const {
  return file + ":" + std::to_string(line) + " [" + section + "]";
}

std::vector<Record> read(const std::string &name,
                         const std::string &lastName) {
  const std::string path = ut::sourceDir() + "/tests/crypto/vectors/" + name;
  std::string text;

  if (!ut::readFile(path, text))
    FAIL("cannot read " + path);

  std::vector<Record> records;
  Record current;
  current.file = name;
  current.line = 0;
  int lineNumber = 0;

  for (const std::string &line : ut::splitLines(text)) {
    ++lineNumber;

    if (line.empty() || line[0] == '#')
      continue;

    if (line[0] == '[') {
      current.section = line.substr(1, line.find(']') - 1);
      current.values.clear();
      continue;
    }

    // "Name = value", or "Name =" for an empty value.
    std::string key, value;
    const size_t equals = line.find(" = ");

    if (equals != std::string::npos) {
      key = line.substr(0, equals);
      value = line.substr(equals + 3);
    } else if (line.size() > 2 &&
               line.compare(line.size() - 2, 2, " =") == 0) {
      key = line.substr(0, line.size() - 2);
    } else {
      FAIL(name + ":" + std::to_string(lineNumber) + ": cannot parse " +
           line);
    }

    current.values[key] = value;

    if (key == lastName) {
      current.line = lineNumber;
      records.push_back(current);
    }
  }

  if (records.empty())
    FAIL(name + " has no records with " + lastName);

  return records;
}

crypto::HashAlgorithm parseHashAlgorithm(const std::string &name) {
  if (name == "SHA-1" || name == "SHA1")
    return crypto::SHA1;

  if (name == "SHA-256" || name == "SHA256")
    return crypto::SHA256;

  if (name == "SHA-384" || name == "SHA384")
    return crypto::SHA384;

  return crypto::UNKNOWN_HASH_ALGORITHM;
}

util::Bytes digest(const crypto::Backend &backend,
                   crypto::HashAlgorithm algorithm,
                   const util::Bytes &message) {
  std::unique_ptr<crypto::Hasher> hasher = backend.createHasher(algorithm);
  REQUIRE(hasher != nullptr);
  util::Bytes result(crypto::getDigestSize(algorithm));
  hasher->update(message.data(), message.size());
  hasher->finish(result.data());
  return result;
}

} // namespace vectorfile
