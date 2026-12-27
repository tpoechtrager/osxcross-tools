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

#include "common/tests/harness/openssl.h"

#include <cstdlib>

#include "common/base/util/text.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace harness {

namespace {

bool isVersion3(const std::string &openssl) {
  const ut::RunResult result =
      ut::runProcess({openssl, "version"}, {"PATH=/usr/bin:/bin"});
  return util::startsWith(result.out, "OpenSSL ") &&
         std::atoi(result.out.c_str() + 8) >= 3;
}

} // unnamed namespace

std::string requireOpenSSL() {
  static const std::string Path = [] {
    std::vector<std::string> dirs;
    const char *path = getenv("PATH");
    std::string list = path ? path : "";

    for (size_t start = 0; start <= list.size();) {
      size_t end = list.find(':', start);

      if (end == std::string::npos)
        end = list.size();

      if (end > start)
        dirs.push_back(list.substr(start, end - start));

      start = end + 1;
    }

    dirs.push_back("/usr/bin");
    dirs.push_back("/usr/local/bin");
    dirs.push_back("/opt/homebrew/bin");
    std::string first;

    for (const std::string &dir : dirs) {
      if (!ut::pathExists(dir + "/openssl"))
        continue;

      if (isVersion3(dir + "/openssl"))
        return dir + "/openssl";

      if (first.empty())
        first = dir + "/openssl";
    }

    return first;
  }();

  if (Path.empty())
    SKIP("openssl is not installed");

  return Path;
}

bool isOpenSSL3() {
  static const bool Version3 = isVersion3(requireOpenSSL());
  return Version3;
}

bool hasCMSWithECKeys() {
  static const bool LibreSSL = util::startsWith(
      ut::runProcess({requireOpenSSL(), "version"}, {"PATH=/usr/bin:/bin"}).out,
      "LibreSSL ");
  return !LibreSSL;
}

void requireOpenSSL3() {
  if (!isOpenSSL3())
    SKIP("needs the openssl tool of OpenSSL 3");
}

ut::RunResult runOpenSSL(const std::vector<std::string> &args,
                         const std::string &stdinText) {
  std::vector<std::string> command(1, requireOpenSSL());

  for (const std::string &arg : args) {
    if (arg != "-legacy" || isOpenSSL3())
      command.push_back(arg);
  }

  const ut::RunResult result =
      ut::runProcess(command, {"PATH=/usr/bin:/bin", "HOME=" + ut::tmpDir()},
                     stdinText, ut::tmpDir(), 6 * ut::DefaultTimeoutSeconds);

  if (result.exitCode != 0) {
    std::string commandLine;

    for (const std::string &arg : command)
      commandLine += " " + arg;

    FAIL("openssl failed:" + commandLine + "\n" + result.err);
  }

  return result;
}

namespace {

void appendHexLine(const std::string &line, util::Bytes &bytes) {
  std::string digits;

  for (char c : line) {
    if (c != ':' && c != ' ')
      digits += c;
  }

  util::Bytes part;
  REQUIRE(util::fromHex(digits, part));
  util::append(bytes, part);
}

// "65537 (0x10001)" as bytes.
util::Bytes parseInlineNumber(const std::string &text) {
  const size_t open = text.find("(0x");
  REQUIRE(open != std::string::npos);
  std::string digits = text.substr(open + 3, text.find(')') - open - 3);

  if (digits.size() % 2)
    digits = "0" + digits;

  util::Bytes bytes;
  REQUIRE(util::fromHex(digits, bytes));
  return bytes;
}

} // unnamed namespace

std::map<std::string, util::Bytes> readKeyFields(const std::string &keyPath) {
  const ut::RunResult result =
      runOpenSSL({"pkey", "-in", keyPath, "-text", "-noout"});
  std::map<std::string, util::Bytes> fields;
  std::string current;

  for (const std::string &line : ut::splitLines(result.out)) {
    if (line.empty())
      continue;

    if (line[0] == ' ') {
      if (!current.empty())
        appendHexLine(line, fields[current]);

      continue;
    }

    const size_t colon = line.find(':');
    current.clear();

    if (colon == std::string::npos)
      continue;

    const std::string name = line.substr(0, colon);
    const std::string rest = line.substr(colon + 1);

    if (rest.empty())
      current = name;
    else if (name == "publicExponent")
      fields[name] = parseInlineNumber(rest);
  }

  return fields;
}

std::string generateKey(const std::string &type, const std::string &name) {
  const std::string path = ut::tmpDir() + "/" + name;

  if (!type.compare(0, 4, "rsa:")) {
    runOpenSSL({"genpkey", "-algorithm", "RSA", "-pkeyopt",
                "rsa_keygen_bits:" + type.substr(4), "-out", path});
  } else if (type == "ec:P-256" || type == "ec:P-384") {
    runOpenSSL({"genpkey", "-algorithm", "EC", "-pkeyopt",
                "ec_paramgen_curve:" + type.substr(3), "-pkeyopt",
                "ec_param_enc:named_curve", "-out", path});
  } else {
    FAIL("unknown key type " + type);
  }

  return path;
}

} // namespace harness
