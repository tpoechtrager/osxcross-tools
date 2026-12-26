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

#include "common/tests/harness/timestamps.h"

#include "common/tests/harness/certificates.h"
#include "common/tests/harness/openssl.h"
#include "common/tests/harness/python.h"
#include "test-framework/files.h"
#include "test-framework/process.h"
#include "test-framework/test.h"

namespace harness {

namespace {

std::string getScript() {
  return std::string(UT_COMMON_DIR) + "/tests/scripts/tsa.py";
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

std::string makeAppleTSA(const std::string &name, const std::string &issuer,
                         const std::string &extension) {
  makeCertificate(name + "ca", issuer,
                  "basicConstraints=critical,CA:TRUE\n"
                  "keyUsage=critical,keyCertSign,cRLSign\n" + extension);
  const std::string tsa = makeTestTSA(name);
  const std::string d = ut::tmpDir() + "/";
  runOpenSSL({"req", "-new", "-key", tsa + "/tsa.key", "-out",
              tsa + "/tsa.csr", "-subj", "/CN=Test TSA/O=Test"});
  REQUIRE(ut::writeFile(tsa + "/tsa.ext",
                        "basicConstraints=critical,CA:FALSE\n"
                        "keyUsage=critical,digitalSignature\n"
                        "extendedKeyUsage=critical,timeStamping\n"));
  runOpenSSL({"x509", "-req", "-in", tsa + "/tsa.csr", "-CA",
              d + name + "ca.pem", "-CAkey", d + name + "ca.key",
              "-set_serial", "9", "-days", "3650", "-extfile",
              tsa + "/tsa.ext", "-out", tsa + "/tsa.pem"});
  std::string config;
  REQUIRE(ut::readFile(tsa + "/tsa.cnf", config));
  REQUIRE(ut::writeFile(tsa + "/tsa.cnf",
                        config + "certs = " + d + name + "ca.pem\n"));
  return tsa;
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

TestTSAServer::TestTSAServer(const std::string &tsa, const std::string &mode)
    : tsa(tsa),
      server(new ScriptServer(getScript(),
                              {"serve", tsa, requireOpenSSL(), mode}, tsa)) {
  url = "http://127.0.0.1:" + server->getPort() + "/ts";
}

int TestTSAServer::getRequestCount() const {
  int count = 0;
  std::string data;

  while (ut::readFile(tsa + "/request-" + std::to_string(count + 1) + ".der",
                      data))
    ++count;

  return count;
}

} // namespace harness
