/***********************************************************************
 *  OSXCross codesign                                                  *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see codesign/COPYING.                       *
 ***********************************************************************/

#ifndef OSXCROSS_CODESIGN_PROGRAM_OPTIONS_H
#define OSXCROSS_CODESIGN_PROGRAM_OPTIONS_H

// The command line of Apple's codesign (man codesign on macOS 26), read as
// getopt_long() reads it: bundled short options ("-fs -"), arguments
// attached or separate, "--name=value", unique prefixes of long names and
// "--" at the end of the options.

#include <cstdint>
#include <string>
#include <vector>

namespace signature {
struct DetachedSignature;
} // namespace signature

namespace program {

enum Action { NO_ACTION, SIGN, VERIFY, DISPLAY, REMOVE, VALIDATE };

struct Options {
  Options();

  Action action;
  std::vector<std::string> paths;
  int verbosity;

  const signature::DetachedSignature *external;
  std::string detachedPath; // -D, --detached

  // Signing
  std::string identity;      // -s
  bool force;                // -f
  std::string identifier;    // -i
  std::string prefix;        // --prefix
  bool hasFlags;             // -o
  uint32_t flags;
  bool hasRequirements;      // -r (also for -d)
  std::string requirements;
  bool hasPageSize;          // -P
  uint32_t pageSize;
  std::string digestAlgorithms; // --digest-algorithm
  bool hasPreserve;          // --preserve-metadata
  bool hasPreserveList;      // --preserve-metadata=..., also empty
  std::string preserve;
  bool hasRuntimeVersion;    // --runtime-version
  uint32_t runtimeVersion;
  bool dryRun;               // --dryrun
  bool deep;                 // --deep
  std::vector<std::string> keychains; // --keychain
  std::string fileList;      // --file-list
  std::string bundleVersion; // --bundle-version
  bool hasTimestamp;         // --timestamp
  bool hasTimestampURL;      // --timestamp=..., also with an empty value
  std::string timestampURL;  // or "none"

  // Signing and display
  std::string constraints[4]; // self, parent, responsible, library
  bool enforceConstraints;
  bool hasEntitlements;      // --entitlements
  std::string entitlements;
  bool forceLibraryEntitlements; // --force-library-entitlements
  bool xml;                  // --xml
  bool der;                  // --der
  std::string architecture;  // -a
  bool allArchitectures;     // --all-architectures
  bool hasExtractCertificates; // --extract-certificates
  std::string extractCertificates;

  bool hasTestRequirement;   // -R
  std::string testRequirement;

  bool continueOnError;      // --continue
  bool ignoreResources;      // --ignore-resources
  bool strictSideband;       // --strict or --strict=sideband
  bool noStrict;             // --no-strict when signing
  bool stripXattrs;          // --strip-disallowed-xattrs
  bool strictSymlinks;       // --strict or --strict=symlinks
  bool strictNone;           // --strict=none, only for verification
  bool checkProfiles;        // --check-profiles (extension)
};

// Reads the arguments. Returns -1 to go on, or the exit status after
// printing a message: 2 for a usage error, 0 for --help.
int parseOptions(int argc, char **argv, Options &options);

void printUsage();

} // namespace program

#endif // OSXCROSS_CODESIGN_PROGRAM_OPTIONS_H
