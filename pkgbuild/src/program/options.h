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
 *  exception for OpenSSL; see pkgbuild/COPYING.                       *
 ***********************************************************************/

#ifndef PKGBUILD_PROGRAM_OPTIONS_H
#define PKGBUILD_PROGRAM_OPTIONS_H

// The command line of pkgbuild:
//
//   pkgbuild [options] --root <directory> <package>
//   pkgbuild [options] --component <bundle> <package>
//   pkgbuild --analyze --root <directory> <property list>
//   pkgbuild [options] --nopayload <package>
//
// Options are read as getopt_long() does. Of an option that is given twice,
// the last one counts, except --component, --filter, --keychain and --cert.

#include <string>
#include <vector>

#include "common/formats/package/payload.h"

namespace program {

struct Options {
  Options()
      : version(false), hasIdentifier(false), hasInstallLocation(false),
        hasPackageVersion(false), noPayload(false), analyze(false),
        quiet(false),
        ownership(package::OWNERSHIP_RECOMMENDED), hasCompression(false),
        hasMinimumVersion(false), sign(false), timestamp(true) {}

  bool version; // --version alone: of this program
  bool hasIdentifier;
  std::string identifier;
  bool hasInstallLocation;
  std::string installLocation;
  bool hasPackageVersion; // --version <version>: of the package
  std::string packageVersion;
  std::string root;    // empty without --root
  std::vector<std::string> components;
  std::string componentPropertyList; // empty without --component-plist
  std::string scripts; // empty without --scripts
  bool noPayload;
  bool analyze;
  bool quiet;
  package::Ownership ownership;
  std::vector<std::string> filters;
  std::string prior;        // empty without --prior
  bool hasCompression;
  std::string compression;
  bool hasMinimumVersion;
  std::string minimumVersion; // --min-os-version
  bool sign; // --sign
  std::string identity;
  std::vector<std::string> keychains;
  std::vector<std::string> certificates; // --cert
  bool timestamp;           // false after --timestamp=none
  std::string timestampURL; // of --timestamp=<url> (extension)
  std::string output;
};

extern const char *const Usage;

// Reads the arguments after the program name. False with the message, without
// the "pkgbuild: " prefix, in 'error' (empty if only the usage is to be
// shown). 'usage' says whether the usage follows the message.
bool parseOptions(const std::vector<std::string> &args, Options &options,
                  std::string &error, bool &usage);

} // namespace program

#endif // PKGBUILD_PROGRAM_OPTIONS_H
