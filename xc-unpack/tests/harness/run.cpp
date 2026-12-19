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
 *  exception for OpenSSL; see xc-unpack/COPYING.                      *
 ***********************************************************************/

#include "harness/run.h"

#include <sstream>

#include "common/base/util/bytes.h"
#include "common/base/util/file.h"
#include "common/crypto/crypto.h"
#include "io/output.h"
#include "program/program.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace harness {

namespace {

class StringSink : public compress::Sink {
public:
  explicit StringSink(std::string &text) : text(text) {}

  bool write(const uint8_t *data, size_t size) override {
    text.append(reinterpret_cast<const char *>(data), size);
    return true;
  }

private:
  std::string &text;
};

std::string hexOf(crypto::HashAlgorithm algorithm, const std::string &bytes) {
  const crypto::Bytes digest = crypto::hash(
      algorithm, reinterpret_cast<const uint8_t *>(bytes.data()),
      bytes.size());
  return util::toHex(digest);
}

} // unnamed namespace

Result runTool(const std::vector<std::string> &args, bool terminal) {
  Result result;
  StringSink out(result.out);
  StringSink err(result.err);
  io::Output output(out, err);
  output.errIsTerminal = terminal;
  result.status = program::run(args, output);
  return result;
}

std::string dataFile(const std::string &name) {
  return ut::dataDir() + "/" + name;
}

bool hasData(const std::string &name) {
  return util::isRegularFile(dataFile(name));
}

std::string readData(const std::string &name) {
  util::Bytes bytes;
  REQUIRE(util::readFile(dataFile(name), bytes));
  return std::string(bytes.begin(), bytes.end());
}

std::vector<std::string> splitLines(const std::string &text) {
  std::vector<std::string> lines;
  std::istringstream stream(text);
  std::string line;

  while (std::getline(stream, line))
    lines.push_back(line);

  return lines;
}

std::vector<std::string> splitTabs(const std::string &line) {
  std::vector<std::string> fields;
  std::string field;
  std::istringstream stream(line);

  while (std::getline(stream, field, '\t'))
    fields.push_back(field);

  if (!line.empty() && line[line.size() - 1] == '\t')
    fields.push_back(std::string());

  return fields;
}

std::string sha256Hex(const std::string &bytes) {
  return hexOf(crypto::SHA256, bytes);
}

std::string sha1Hex(const std::string &bytes) {
  return hexOf(crypto::SHA1, bytes);
}

} // namespace harness
