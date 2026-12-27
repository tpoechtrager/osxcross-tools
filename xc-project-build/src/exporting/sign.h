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

#ifndef OSXCROSS_XC_PROJECT_BUILD_EXPORTING_SIGN_H
#define OSXCROSS_XC_PROJECT_BUILD_EXPORTING_SIGN_H

// Signing the copy of an archived app for distribution.

#include <cstdint>
#include <string>
#include <vector>

#include "common/codesign/profile/profile.h"
#include "exporting/archive.h"
#include "exporting/codesign.h"
#include "exporting/options.h"

namespace exporting {

struct SignRequest {
  SignRequest() : now(0), timestamps(true) {}

  std::string app;     // the copy, which is changed
  Archive archive;
  ExportOptions options;
  std::vector<std::string> profilePaths; // named ones
  std::vector<std::string> profileDirs;  // the default ones
  profile::TrustSettings trust;
  int64_t now;
  std::string codesign; // the program
  std::string work;     // a directory for temporary files
  bool timestamps;      // Developer ID signatures get one
  std::vector<std::string> keychains;
};

// An app or app extension of the result.
struct SignedProduct {
  SignedProduct() : provisioned(false) {}

  std::string path; // in the copy
  BundleInfo info;
  bool provisioned;
  profile::Profile profile;
  plist::Value entitlements;
  Signature signature; // the new one
};

struct SignResult {
  std::string team;
  std::vector<SignedProduct> products; // the app last
  std::vector<std::string> warnings;
};

// Signs all code of the app from the inside out. Every app and extension
// gets its profile and identity, and all of them are resolved before
// anything in the copy is changed. Afterwards the signatures, their
// certificate, entitlements and the embedded profiles are checked.
bool signApp(const SignRequest &request, SignResult &result,
             std::string &error);

} // namespace exporting

#endif // OSXCROSS_XC_PROJECT_BUILD_EXPORTING_SIGN_H
