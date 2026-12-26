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

#ifndef OSXCROSS_COMMON_CODESIGN_DISTRIBUTION_REPORT_H
#define OSXCROSS_COMMON_CODESIGN_DISTRIBUTION_REPORT_H

// The rules for macOS software that is distributed with Developer ID, and
// what the check of files found. The rules are those of Apple's
// documentation ("Notarizing macOS software before distribution" and
// "Resolving common notarization issues"). Apple does not document all that
// its notary service looks at.

#include <cstddef>
#include <string>
#include <vector>

namespace distribution {

enum Level {
  LEVEL_ERROR,      // breaks a rule that Apple documents
  LEVEL_WARNING,    // may be right, but often is not
  LEVEL_NOT_CHECKED // nothing is known about the result of Apple's service
};

struct Rule {
  // Never changes, so that scripts can depend on it: "no-timestamp".
  const char *id;
  Level level;
  const char *message;
  const char *advice; // what to do; empty if nothing
};

extern const Rule Unsigned;
extern const Rule Adhoc;
extern const Rule LinkerSigned;
extern const Rule InvalidSignature;
extern const Rule BrokenSeal;
extern const Rule WrongCertificate;
extern const Rule CertificateExpired;
extern const Rule NoTimestamp;
extern const Rule TimestampAuthority;
extern const Rule NoHardenedRuntime;
extern const Rule GetTaskAllow;
extern const Rule EntitlementsFormat;
extern const Rule OldSDK;

extern const Rule GetTaskAllowPlugins;
extern const Rule FileInMacOS;
extern const Rule DamagedFile;

extern const Rule RuntimeNotChecked;
extern const Rule UnknownSDK;
extern const Rule Scripts;
extern const Rule StaticLibraries;
extern const Rule ObjectFiles;
extern const Rule DebugInformation;
extern const Rule Archives;

// All of them, the errors first.
const std::vector<const Rule *> &getRules();

struct Finding {
  Finding() : rule(nullptr) {}

  const Rule *rule;
  std::string path;
  // Empty for a thin file without a known architecture and for what is not
  // about one architecture.
  std::vector<std::string> architectures;
  std::vector<std::string> details;
};

struct Report {
  Report() : codeFiles(0), bundles(0) {}

  size_t codeFiles; // Mach-O files whose signature was checked
  size_t bundles;
  std::vector<Finding> findings; // in the order of the files

  size_t count(Level level) const;

  // Adds a finding. The same one for another architecture of the file is
  // added to the first.
  void add(const Rule &rule, const std::string &path,
           const std::string &architecture = std::string(),
           const std::vector<std::string> &details =
               std::vector<std::string>());
};

} // namespace distribution

#endif // OSXCROSS_COMMON_CODESIGN_DISTRIBUTION_REPORT_H
