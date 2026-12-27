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
 *  exception for OpenSSL; see notarytool/COPYING.                     *
 ***********************************************************************/

#include "harness/notary-service.h"

#include <cstdlib>

#include <sys/stat.h>

#include "common/tests/harness/openssl.h"
#include "common/tests/harness/python.h"
#include "common/tls/tls.h"
#include "test-framework/files.h"
#include "test-framework/process.h"
#include "test-framework/test.h"

namespace harness {

namespace {

const char *const KeyID = "2X9R4HXF34";

const ut::EnvironmentSetup Setup([] {
  setenv("https_proxy", "none://", /*overwrite=*/1);

  for (const char *name :
       {"HTTPS_PROXY", "no_proxy", "NO_PROXY",
        "OSXCROSS_TOOLS_NOTARYTOOL_KEY_FILE",
        "OSXCROSS_TOOLS_NOTARYTOOL_KEY_ID",
        "OSXCROSS_TOOLS_NOTARYTOOL_ISSUER"})
    unsetenv(name);
});

std::string getScript() {
  return std::string(UT_SOURCE_DIR) + "/tests/scripts/notary-server.py";
}

} // unnamed namespace

const char *const SubmissionID = "2efe2717-52ef-43a5-96dc-0797e4ca1041";

const char *const UntestedNote =
    "notarytool: note: this program was tested only with a server of its own, "
    "not with Apple's service\n";

int64_t JumpingClock::getTime() {
  return service::Clock::getTime() + offset + error;
}

double JumpingClock::getSteadyTime() {
  return service::Clock::getSteadyTime() + static_cast<double>(offset);
}

void JumpingClock::sleep(int seconds) {
  sleeps.push_back(seconds);
  offset += seconds;
  REQUIRE(ut::writeFile(path, std::to_string(offset)));
}

NotaryService::NotaryService(const std::vector<std::string> &answers,
                             const std::string &issuer)
    : dir(ut::tmpDir() + "/notary"), clock(dir + "/clock"),
      isTerminal(false), issuer(issuer) {
  if (tls::getBackends().empty())
    SKIP("built without TLS");

  const std::string openssl = requireOpenSSL();
  const ut::RunResult setup = ut::runProcess(
      {requirePython(), "-I", getScript(), "setup", dir, openssl},
      {"PATH=/usr/bin:/bin"}, std::string(), ut::tmpDir(),
      6 * ut::DefaultTimeoutSeconds);

  if (setup.exitCode != 0)
    FAIL("notary-server.py setup failed:\n" + setup.err);

  key = generateKey("ec:P-256", "AuthKey.p8");
  REQUIRE(chmod(key.c_str(), 0600) == 0);
  runOpenSSL({"pkey", "-in", key, "-pubout", "-out", dir + "/public.pem"});
  std::vector<std::string> args = {
      "serve", dir, openssl, dir + "/public.pem", KeyID, issuer};
  args.insert(args.end(), answers.begin(), answers.end());
  server.reset(new ScriptServer(getScript(), args, dir));
}

std::vector<std::string> NotaryService::getLogin() const {
  std::vector<std::string> login = {"--key", key, "--key-id", KeyID};

  if (!issuer.empty()) {
    login.push_back("--issuer");
    login.push_back(issuer);
  }

  return login;
}

Result NotaryService::run(const std::vector<std::string> &args) {
  std::vector<std::string> all = args;
  const std::vector<std::string> login = getLogin();
  all.insert(all.begin() + 1, login.begin(), login.end());
  return runPlain(all);
}

void NotaryService::call(const std::function<void()> &function) {
  const ut::ScopedEnv proxy(
      "https_proxy", ("http://127.0.0.1:" + server->getPort()).c_str());
  const ut::ScopedEnv roots("SSL_CERT_FILE", (dir + "/ca.pem").c_str());
  function();
}

Result NotaryService::runPlain(const std::vector<std::string> &args) {
  program::Environment environment;
  environment.clock = &clock;
  environment.isTerminal = isTerminal;
  Result result;
  call([&] { result = runNotarytool(args, environment); });
  CHECK_EQ(read("problems.txt"), "");

  std::string keyText;
  REQUIRE(ut::readFile(key, keyText));
  std::vector<std::string> secrets = ut::splitLines(read("secrets.txt"));

  for (const std::string &line : ut::splitLines(keyText)) {
    if (line.size() > 16 && line[0] != '-')
      secrets.push_back(line);
  }

  for (const std::string &secret : secrets) {
    if (ut::contains(result.out + result.err, secret))
      FAIL("a secret in the output:\n" + result.out + result.err);
  }

  return result;
}

std::string NotaryService::getRequests() const {
  return read("requests.txt");
}

std::string NotaryService::read(const std::string &name) const {
  std::string text;
  ut::readFile(dir + "/" + name, text);
  return text;
}

} // namespace harness
