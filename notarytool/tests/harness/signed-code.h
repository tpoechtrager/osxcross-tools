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

#ifndef OSXCROSS_NOTARYTOOL_TESTS_HARNESS_SIGNED_CODE_H
#define OSXCROSS_NOTARYTOOL_TESTS_HARNESS_SIGNED_CODE_H

// Programs and apps that codesign of this repository signs with a test PKI
// in place of Apple's, and running notarytool with it.

#include <memory>
#include <string>
#include <vector>

#include "common/base/json/json.h"
#include "common/base/util/bytes.h"
#include "common/tests/harness/timestamps.h"

namespace harness {

struct Result {
  Result() : status(-1) {}

  int status;
  std::string out;
  std::string err;
};

class SignedCode {
public:
  // Makes the PKI and a time-stamp authority under its root, and serves the
  // authority on 127.0.0.1.
  SignedCode();

  // Signs with the identity <kind>-identity.pem of the PKI
  // (common/tests/scripts/mkpki.sh), or ad hoc for "". 'options' come after
  // the default ones: --options runtime and --timestamp with the authority.
  void sign(const std::string &path, const std::string &kind = "developer-id",
            const std::vector<std::string> &options =
                std::vector<std::string>()) const;

  // The same without the default options.
  void signPlain(const std::string &path, const std::string &identity,
                 const std::vector<std::string> &options) const;

  // Runs notarytool in the test process. The root of the PKI stands for that
  // of Apple.
  Result run(const std::vector<std::string> &args) const;

  // The findings of "check --json <path>" that are errors or warnings, one
  // per line and sorted: "<id> <path below 'path'> <architectures>".
  std::string check(const std::string &path) const;

  const std::string &getURL() const { return url; }

  std::string pki; // the directory

private:
  util::Bytes root;
  std::string url;
  std::unique_ptr<TestTSAServer> server;
};

// Copies macho/<fixture> to ut::tmpDir()/<name> and returns the path.
std::string copyProgram(const std::string &fixture, const std::string &name);

// ut::tmpDir()/App.app with MacOS/App (arm64), MacOS/helper (universal),
// Resources/a.txt, a versioned framework Lib and PlugIns/Plugin.bundle,
// unsigned.
std::string makeApp();

// Sets the version of the SDK in each architecture of a file, packed as
// xxxx.yy.zz.
void setSDK(const std::string &path, uint32_t sdk);

// Changes one byte of the code, that of the last architecture.
void damage(const std::string &path);

// Joins thin files as lipo does.
void makeUniversal(const std::string &path,
                   const std::vector<std::string> &files);

} // namespace harness

#endif // OSXCROSS_NOTARYTOOL_TESTS_HARNESS_SIGNED_CODE_H
