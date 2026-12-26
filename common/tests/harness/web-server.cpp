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

#include "common/tests/harness/web-server.h"

#include "common/tests/harness/openssl.h"
#include "common/tests/harness/python.h"
#include "test-framework/files.h"
#include "test-framework/process.h"
#include "test-framework/test.h"

namespace harness {

namespace {

std::string getScript() {
  return std::string(UT_COMMON_DIR) + "/tests/scripts/web.py";
}

std::string readLine(const std::string &path) {
  std::string text;
  ut::readFile(path, text);
  return text.substr(0, text.find('\n'));
}

} // unnamed namespace

std::string makeWebPKI(const std::string &name) {
  const std::string dir = ut::tmpDir() + "/" + name;
  const ut::RunResult result = ut::runProcess(
      {requirePython(), "-I", getScript(), "setup", dir, requireOpenSSL()},
      {"PATH=/usr/bin:/bin"}, std::string(), ut::tmpDir(),
      6 * ut::DefaultTimeoutSeconds);

  if (result.exitCode != 0)
    FAIL("web.py setup failed:\n" + result.err);

  return dir;
}

std::vector<std::string> getTLSVersions() {
  std::vector<std::string> versions(1, "1.2");

  if (runPython("import ssl; print(ssl.HAS_TLSv1_3)").out == "True\n")
    versions.push_back("1.3");

  return versions;
}

WebServer::WebServer(const std::string &mode, const std::string &certificate,
                     const std::string &version)
    : secure(!certificate.empty()) {
  static int count = 0;
  dir = ut::tmpDir() + "/web-server-" + std::to_string(++count);
  REQUIRE(ut::makeDirs(dir));
  server.reset(new ScriptServer(
      getScript(), {"serve", dir, mode, certificate, version}, dir));
}

std::string WebServer::getURL(const std::string &path) const {
  return (secure ? "https://localhost:" : "http://localhost:") +
         getPort() + path;
}

std::string WebServer::getRequest(int number) const {
  std::string text;
  ut::readFile(dir + "/request-" + std::to_string(number) + ".txt", text);
  return text;
}

std::string WebServer::getBody(int number) const {
  return readLine(dir + "/body-" + std::to_string(number) + ".txt");
}

} // namespace harness
