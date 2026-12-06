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

#include "harness/timestamps.h"

#include "harness/openssl.h"
#include "harness/python.h"
#include "test-framework/files.h"
#include "test-framework/process.h"
#include "test-framework/test.h"

namespace harness {

namespace {

std::string getScript() {
  return ut::sourceDir() + "/tests/scripts/tsa.py";
}

} // unnamed namespace

std::string makeTestTSA(const std::string &name,
                        const std::vector<std::string> &dates) {
  const std::string dir = ut::tmpDir() + "/" + name;
  std::vector<std::string> command = {requirePython(), "-I", getScript(),
                                      "setup", dir, requireOpenSSL()};
  command.insert(command.end(), dates.begin(), dates.end());
  const ut::RunResult result =
      ut::runProcess(command, {"PATH=/usr/bin:/bin"}, std::string(),
                     ut::tmpDir(), 6 * ut::DefaultTimeoutSeconds);

  if (result.exitCode != 0)
    FAIL("tsa.py setup failed:\n" + result.err);

  return dir;
}

util::Bytes makeTimestampToken(const std::string &tsa, const util::Bytes &data,
                               const std::string &digest, bool certificates,
                               std::string *nonce) {
  const std::string base = tsa + "/token-" + digest;
  REQUIRE(ut::writeFile(base + ".data", util::toString(data)));
  std::vector<std::string> query = {"ts", "-query", "-data", base + ".data",
                                    "-" + digest, "-out", base + ".tsq"};

  if (certificates)
    query.push_back("-cert");

  runOpenSSL(query);
  runOpenSSL({"ts", "-reply", "-queryfile", base + ".tsq", "-config",
              tsa + "/tsa.cnf", "-token_out", "-out", base + ".der"});

  if (nonce) {
    const std::string text =
        runOpenSSL({"ts", "-query", "-in", base + ".tsq", "-text"}).out;
    const size_t at = text.find("Nonce: 0x");
    REQUIRE(at != std::string::npos);
    *nonce = text.substr(at + 9, text.find('\n', at) - at - 9);
  }

  std::string token;
  REQUIRE(ut::readFile(base + ".der", token));
  return util::toBytes(token);
}

} // namespace harness
