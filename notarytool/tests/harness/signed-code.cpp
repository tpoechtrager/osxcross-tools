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

#include "harness/signed-code.h"

#include <algorithm>
#include <sstream>

#include "common/base/macho/file.h"
#include "common/base/macho/macho.h"
#include "common/crypto/x509/x509.h"
#include "common/tests/harness/certificates.h"
#include "common/tests/harness/macho-fixtures.h"
#include "common/tests/harness/openssl.h"
#include "program/program.h"
#include "test-framework/files.h"
#include "test-framework/process.h"
#include "test-framework/test.h"

namespace harness {

namespace {

std::string read(const std::string &path) {
  std::string content;
  REQUIRE(ut::readFile(path, content));
  return content;
}

void writeInfoPlist(const std::string &path, const std::string &name) {
  REQUIRE(ut::writeFile(
      path, "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
            "<plist version=\"1.0\">\n<dict>\n"
            "\t<key>CFBundleIdentifier</key>\n\t<string>com.example." +
                name +
                "</string>\n"
                "\t<key>CFBundleExecutable</key>\n\t<string>" +
                name + "</string>\n</dict>\n</plist>\n"));
}

} // unnamed namespace

SignedCode::SignedCode() {
  requireOpenSSL3();
  pki = makeApplePKI();
  const std::vector<x509::Certificate> certificates =
      x509::readPEMCertificates(util::toBytes(read(pki + "/root.pem")));
  REQUIRE(certificates.size() == 1);
  root = certificates.front().der;

  // Apple's tokens have the chain up to the root.
  const std::string tsa = makeAppleTSA("tsa", "apple-pki/root");
  const std::string ca = ut::tmpDir() + "/tsaca.pem";
  REQUIRE(ut::writeFile(ca, read(ca) + read(pki + "/root.pem")));
  server.reset(new TestTSAServer(tsa, "reply"));
  url = server->getURL();
}

void SignedCode::signPlain(const std::string &path,
                           const std::string &identity,
                           const std::vector<std::string> &options) const {
  std::vector<std::string> command = {UT_CODESIGN, "-f", "-s", identity};
  command.insert(command.end(), options.begin(), options.end());
  command.push_back(path);
  const ut::RunResult result = ut::runProcess(
      command, {"PATH=/usr/bin:/bin", "HOME=" + ut::tmpDir()}, std::string(),
      ut::tmpDir());

  if (result.exitCode != 0)
    FAIL("codesign failed: " + result.err);
}

void SignedCode::sign(const std::string &path, const std::string &kind,
                      const std::vector<std::string> &options) const {
  std::vector<std::string> all = {"--options", "runtime",
                                  "--timestamp=" + url};
  all.insert(all.end(), options.begin(), options.end());
  signPlain(path, kind.empty() ? "-" : pki + "/" + kind + "-identity.pem",
            all);
}

Result SignedCode::run(const std::vector<std::string> &args) const {
  Result result;
  std::ostringstream out, err;
  result.status =
      program::run(args, out, err, [this](const util::Bytes &certificate) {
        return certificate == root;
      });
  result.out = out.str();
  result.err = err.str();
  return result;
}

std::string SignedCode::check(const std::string &path) const {
  const Result result = run({"check", "--json", path});

  if (result.status == 2)
    FAIL("check failed: " + result.err);

  json::Value root;
  REQUIRE(json::parse(result.out, root));
  std::vector<std::string> lines;
  bool errors = false;

  for (const json::Value &finding : root["findings"].values) {
    if (finding["level"].string == "not checked")
      continue;

    errors = errors || finding["level"].string == "error";
    const std::string &file = finding["path"].string;
    REQUIRE(file.compare(0, path.size(), path) == 0);
    std::string line = finding["id"].string;

    if (file != path)
      line += " " + file.substr(path.size() + 1);

    for (const json::Value &architecture : finding["architectures"].values)
      line += " " + architecture.string;

    lines.push_back(line);
  }

  CHECK_EQ(result.status, errors ? 1 : 0);
  std::sort(lines.begin(), lines.end());
  std::string text;

  for (const std::string &line : lines)
    text += line + "\n";

  return text;
}

std::string copyProgram(const std::string &fixture, const std::string &name) {
  const std::string path = ut::tmpDir() + "/" + name;
  REQUIRE(ut::writeFile(path, util::toString(readMachO(fixture)), 0755));
  return path;
}

std::string makeApp() {
  const std::string contents = "App.app/Contents";
  const std::string dir = ut::tmpDir() + "/" + contents;
  writeInfoPlist(dir + "/Info.plist", "App");
  copyProgram("arm64-exe", contents + "/MacOS/App");
  copyProgram("universal", contents + "/MacOS/helper");
  REQUIRE(ut::writeFile(dir + "/Resources/a.txt", "resource a\n"));

  const std::string framework = "/Frameworks/Lib.framework";
  copyProgram("arm64-dylib", contents + framework + "/Versions/A/Lib");
  writeInfoPlist(dir + framework + "/Versions/A/Resources/Info.plist", "Lib");
  REQUIRE(ut::makeSymlink("A", dir + framework + "/Versions/Current"));
  REQUIRE(ut::makeSymlink("Versions/Current/Lib", dir + framework + "/Lib"));
  REQUIRE(ut::makeSymlink("Versions/Current/Resources",
                          dir + framework + "/Resources"));

  const std::string plugin = "/PlugIns/Plugin.bundle/Contents";
  writeInfoPlist(dir + plugin + "/Info.plist", "Plugin");
  copyProgram("arm64-bundle", contents + plugin + "/MacOS/Plugin");
  return ut::tmpDir() + "/App.app";
}

void setSDK(const std::string &path, uint32_t sdk) {
  util::Bytes data = util::toBytes(read(path));
  macho::Container container;
  std::string error;
  REQUIRE(macho::parseContainer(data, container, error));

  for (const macho::Slice &slice : container.slices) {
    uint8_t *command = &data[static_cast<size_t>(slice.offset)] + 32;
    const uint32_t count = util::readLE32(command - 16);
    bool found = false;

    for (uint32_t i = 0; i < count; ++i) {
      if (util::readLE32(command) == macho::LCBuildVersion) {
        util::writeLE32(command + 16, sdk);
        found = true;
      }

      command += util::readLE32(command + 4);
    }

    REQUIRE(found);
  }

  REQUIRE(ut::writeFile(path, util::toString(data), 0755));
}

void damage(const std::string &path) {
  util::Bytes data = util::toBytes(read(path));
  macho::Container container;
  std::string error;
  REQUIRE(macho::parseContainer(data, container, error));
  data[static_cast<size_t>(container.slices.back().offset) + 0x1000] ^= 1;
  REQUIRE(ut::writeFile(path, util::toString(data), 0755));
}

void makeUniversal(const std::string &path,
                   const std::vector<std::string> &files) {
  macho::Container universal;
  universal.fat = true;
  std::vector<util::Bytes> slices;

  for (const std::string &file : files) {
    macho::Container thin;
    std::string error;
    slices.push_back(util::toBytes(read(file)));
    REQUIRE(macho::parseContainer(slices.back(), thin, error));
    universal.slices.push_back(thin.slices.front());
  }

  REQUIRE(ut::writeFile(
      path, util::toString(macho::assemble(universal, slices)), 0755));
}

} // namespace harness
