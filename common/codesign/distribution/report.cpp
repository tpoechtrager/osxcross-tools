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

#include "common/codesign/distribution/report.h"

#include <algorithm>

namespace distribution {

const Rule Unsigned = {
    "unsigned", LEVEL_ERROR, "not signed",
    "Sign it with a Developer ID Application certificate, the hardened "
    "runtime and a timestamp: codesign -s <identity> --options runtime "
    "--timestamp <file>"};
const Rule Adhoc = {
    "ad-hoc", LEVEL_ERROR, "signed without a certificate (ad hoc)",
    "Sign it with a Developer ID Application certificate, the hardened "
    "runtime and a timestamp: codesign -f -s <identity> --options runtime "
    "--timestamp <file>"};
const Rule LinkerSigned = {
    "linker-signed", LEVEL_ERROR, "signed only by the linker (ad hoc)",
    "Sign it with a Developer ID Application certificate, the hardened "
    "runtime and a timestamp: codesign -s <identity> --options runtime "
    "--timestamp <file>"};
const Rule InvalidSignature = {
    "invalid-signature", LEVEL_ERROR, "the signature is not valid",
    "Sign it again, after the last change to the file."};
const Rule BrokenSeal = {
    "broken-seal", LEVEL_ERROR, "the bundle does not match its signature",
    "Sign the bundle again after the last change, nested code before the "
    "bundle that contains it."};
const Rule WrongCertificate = {
    "wrong-certificate", LEVEL_ERROR,
    "not signed with a Developer ID Application certificate",
    "Sign it with a Developer ID Application certificate. Certificates for "
    "development and for the App Store are not accepted."};
const Rule CertificateExpired = {
    "certificate-expired", LEVEL_ERROR,
    "the certificate was not valid at the time of signing",
    "Sign it with a certificate that is valid now."};
const Rule NoTimestamp = {
    "no-timestamp", LEVEL_ERROR, "the signature has no secure timestamp",
    "Sign it with --timestamp."};
const Rule TimestampAuthority = {
    "timestamp-authority", LEVEL_ERROR,
    "the timestamp is not from Apple's service",
    "Sign it with --timestamp, without the address of another service."};
const Rule NoHardenedRuntime = {
    "no-hardened-runtime", LEVEL_ERROR, "the hardened runtime is not enabled",
    "Sign it with --options runtime."};
const Rule GetTaskAllow = {
    "get-task-allow", LEVEL_ERROR,
    "the entitlement com.apple.security.get-task-allow is set",
    "Sign it without this entitlement. It is only for debugging."};
const Rule EntitlementsFormat = {
    "entitlements-format", LEVEL_ERROR,
    "the entitlements are not a plain XML property list",
    "Write the entitlements as an XML property list in ASCII, without a byte "
    "order mark, and sign it again."};
const Rule OldSDK = {
    "old-sdk", LEVEL_ERROR, "built with a macOS SDK older than 10.9",
    "Build it with the SDK of macOS 10.9 or later. The minimum version of "
    "macOS can be older."};

const Rule GetTaskAllowPlugins = {
    "get-task-allow-plugins", LEVEL_WARNING,
    "the entitlement com.apple.security.get-task-allow is set, together with "
    "disabled library validation",
    "Apple allows this only for programs that load plug-ins of others. "
    "Remove the entitlement if it is for debugging."};
const Rule FileInMacOS = {
    "file-in-macos", LEVEL_WARNING, "not a program, but in Contents/MacOS",
    "Move data to Contents/Resources. codesign takes every file in "
    "Contents/MacOS for code."};
const Rule DamagedFile = {
    "damaged-file", LEVEL_WARNING,
    "begins like a Mach-O file, but cannot be read",
    "Check whether the file is complete."};

const Rule RuntimeNotChecked = {
    "runtime", LEVEL_NOT_CHECKED,
    "whether this kind of file needs the hardened runtime", ""};
const Rule UnknownSDK = {
    "unknown-sdk", LEVEL_NOT_CHECKED,
    "the version of the SDK, which is not in the file", ""};
const Rule Scripts = {"script", LEVEL_NOT_CHECKED, "scripts", ""};
const Rule StaticLibraries = {
    "static-library", LEVEL_NOT_CHECKED, "static libraries", ""};
const Rule ObjectFiles = {
    "object-file", LEVEL_NOT_CHECKED, "object files", ""};
const Rule DebugInformation = {
    "debug-information", LEVEL_NOT_CHECKED, "debug information", ""};
const Rule Archives = {
    "archive", LEVEL_NOT_CHECKED,
    "archives, whose content Apple's service may look at", ""};

const std::vector<const Rule *> &getRules() {
  static const std::vector<const Rule *> Rules = {
      &Unsigned,          &Adhoc,
      &LinkerSigned,      &InvalidSignature,
      &BrokenSeal,        &WrongCertificate,
      &CertificateExpired, &NoTimestamp,
      &TimestampAuthority, &NoHardenedRuntime,
      &GetTaskAllow,      &EntitlementsFormat,
      &OldSDK,            &GetTaskAllowPlugins,
      &FileInMacOS,       &DamagedFile,
      &RuntimeNotChecked, &UnknownSDK,
      &Scripts,           &StaticLibraries,
      &ObjectFiles,       &DebugInformation,
      &Archives};
  return Rules;
}

size_t Report::count(Level level) const {
  return static_cast<size_t>(
      std::count_if(findings.begin(), findings.end(),
                    [level](const Finding &finding) {
                      return finding.rule->level == level;
                    }));
}

void Report::add(const Rule &rule, const std::string &path,
                 const std::string &architecture,
                 const std::vector<std::string> &details) {
  // The findings of one file are next to each other.
  for (auto it = findings.rbegin(); it != findings.rend() && it->path == path;
       ++it) {
    if (it->rule == &rule && it->details == details && !architecture.empty()) {
      if (std::find(it->architectures.begin(), it->architectures.end(),
                    architecture) == it->architectures.end())
        it->architectures.push_back(architecture);

      return;
    }
  }

  Finding finding;
  finding.rule = &rule;
  finding.path = path;
  finding.details = details;

  if (!architecture.empty())
    finding.architectures.push_back(architecture);

  findings.push_back(finding);
}

} // namespace distribution
