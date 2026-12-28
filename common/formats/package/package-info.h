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

#ifndef OSXCROSS_COMMON_FORMATS_PACKAGE_PACKAGE_INFO_H
#define OSXCROSS_COMMON_FORMATS_PACKAGE_PACKAGE_INFO_H

// The PackageInfo member of a component package.

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace package {

const size_t MaxPackageInfoSize = 16 << 20;

// A value of an Info.plist. A missing one is not the same as an empty one.
struct PlistString {
  PlistString() : present(false) {}
  PlistString(const std::string &text) : present(true), text(text) {}

  bool present;
  std::string text;
};

// A <bundle> with the values of an Info.plist. Missing versions are left out.
struct BundleRecord {
  std::string path; // "./Name.app"
  std::string id;
  PlistString shortVersion;
  PlistString version;
};

struct PreviousBundleName {
  std::string id;
  std::string name;
};

struct PackageScript {
  std::string file; // "./preinstall"
  std::string componentId;
  std::string timeout;
};

struct PackageInfo {
  PackageInfo()
      : hasInstallLocation(false), auth("root"), preserveXattr(false),
        hasPayload(false), largeSegmented(false), numberOfFiles(0),
        installKBytes(0) {}

  std::string identifier;
  std::string version;
  bool hasInstallLocation;
  std::string installLocation;
  std::string generatorVersion;
  std::string contentType; // "in-app" for productbuild --content
  std::string auth;
  bool preserveXattr; // of a bundle that productbuild packs itself
  std::string minimumSystemVersion; // empty: none

  bool hasPayload;
  bool largeSegmented; // a payload that was made with --large-payload
  uint64_t numberOfFiles;
  uint64_t installKBytes;

  std::vector<BundleRecord> bundles;
  // The identifiers that the lists name.
  std::vector<std::string> bundleVersion;
  std::vector<std::string> upgradeBundle;
  std::vector<std::string> updateBundle;
  std::vector<std::string> atomicUpdateBundle;
  std::vector<std::string> strictIdentifier;
  std::vector<std::string> relocate;
  std::vector<PreviousBundleName> previousBundleNames;

  std::vector<PackageScript> preinstall;
  std::vector<PackageScript> postinstall;
};

// The document as Apple's pkgbuild lays it out. Fails for a value that is not
// UTF-8 text that XML can hold.
bool writePackageInfo(const PackageInfo &info, std::string &document,
                      std::string &error);

// Reads a document of any tool; what is not known here is left out.
bool readPackageInfo(const std::vector<uint8_t> &document, PackageInfo &info,
                     std::string &error);

} // namespace package

#endif // OSXCROSS_COMMON_FORMATS_PACKAGE_PACKAGE_INFO_H
