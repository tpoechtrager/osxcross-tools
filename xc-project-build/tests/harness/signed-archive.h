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

#ifndef OSXCROSS_XC_PROJECT_BUILD_TESTS_HARNESS_SIGNED_ARCHIVE_H
#define OSXCROSS_XC_PROJECT_BUILD_TESTS_HARNESS_SIGNED_ARCHIVE_H

// An archive signed for development with the codesign of this repository,
// with the identities and profiles of a test PKI.

#include <string>
#include <vector>

namespace harness {

struct SignedArchive {
  // Writes the PKI, the keychain directory 'keys' with the development and
  // the distribution identity, the profiles "dev", "adhoc" and "wildstore" of
  // org.example.*, "store" of the app and "store.s" of the extension in
  // 'profiles' and the archive of the app org.example.a with the extension
  // PlugIns/S.appex and a framework.
  //
  // For macOS, the app has neither of the two. 'keys' also gets the Developer
  // ID and the Mac installer identity, and the profiles are "dev" and "store".
  explicit SignedArchive(bool macOS = false);

  void addProfile(const std::string &name, const std::string &appID,
                  const std::string &kind,
                  const std::vector<std::string> &options);
  std::string writeEntitlements(const std::string &bundleID);
  void sign(const std::string &path, const std::string &entitlements);
  std::string app() const; // in the archive

  const bool macOS;
  std::string pki, keys, profiles, path, work;
};

} // namespace harness

#endif // OSXCROSS_XC_PROJECT_BUILD_TESTS_HARNESS_SIGNED_ARCHIVE_H
