/***********************************************************************
 *  OSXCross xc-project-build                                          *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see xc-project-build/COPYING.               *
 ***********************************************************************/

#ifndef OSXCROSS_XC_PROJECT_BUILD_EXPORTING_CODESIGN_H
#define OSXCROSS_XC_PROJECT_BUILD_EXPORTING_CODESIGN_H

// Reading, signing and checking code with the codesign program.

#include <string>
#include <vector>

#include "common/base/plist/plist.h"
#include "common/base/util/bytes.h"

namespace exporting {

// Runs a program and returns its standard output and error. False if it
// cannot be started or fails; 'output' has what it wrote then, too.
bool runTool(const std::vector<std::string> &command, std::string &output);

struct Signature {
  Signature() : isSigned(false), hardenedRuntime(false) {
    entitlements = plist::makeDict();
  }

  bool isSigned;
  bool hardenedRuntime;
  std::string identifier;
  std::string team; // empty for an ad hoc signature
  plist::Value entitlements;
  util::Bytes certificate; // of the signer, DER
};

class Codesign {
public:
  // 'work' is a directory for the certificates that are read.
  Codesign(const std::string &program, const std::string &work)
      : program(program), work(work) {}

  // Reads a signature, without checking it. Code without one is no error.
  bool read(const std::string &path, Signature &signature,
            std::string &error);

  // codesign --verify --strict, with --deep for an app with what is in it.
  bool verify(const std::string &path, bool deep, std::string &error);

  // codesign with these arguments.
  bool run(const std::vector<std::string> &args, std::string &error);

private:
  std::string program;
  std::string work;
};

} // namespace exporting

#endif // OSXCROSS_XC_PROJECT_BUILD_EXPORTING_CODESIGN_H
