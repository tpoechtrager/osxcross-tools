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
 *  exception for OpenSSL; see xc-sdk-gen/COPYING.                     *
 ***********************************************************************/

#ifndef XC_SDK_GEN_SDK_PATH_H
#define XC_SDK_GEN_SDK_PATH_H

// Where a path of the cpio archive of an Xcode .xip belongs. The paths look
// like ./Xcode.app/Contents/Developer/Platforms/MacOSX.platform/Developer/
// SDKs/MacOSX27.3.sdk/usr/include/stdio.h.

#include <string>

namespace sdk {

struct Location {
  enum Kind {
    OTHER,
    SDK_ENTRY, // an entry in the SDKs directory of a platform
    TOOLCHAIN  // an entry of XcodeDefault.xctoolchain
  };

  Location() : kind(OTHER) {}

  Kind kind;
  std::string app;      // "Xcode.app", "Xcode-beta.app"
  std::string platform; // SDK_ENTRY: "MacOSX" for MacOSX.platform
  std::string sdk;      // SDK_ENTRY: the name in the SDKs directory,
                        // empty for the SDKs directory itself
  // SDK_ENTRY: the path inside the SDK directory, empty for the directory
  // itself. TOOLCHAIN: the path inside the toolchain ("usr/share/man/man1").
  std::string rest;
};

// True for the name of the application: Xcode.app, Xcode-beta.app,
// Xcode_16.app (what "^Xcode.*.app" of gen_sdk_package.sh matches, without
// a '/').
bool isAppName(const std::string &name);

// The path without a leading "./"; "." gives the empty string.
std::string stripDotSlash(const std::string &path);

// True if 'name' can be the name of a file that the tool creates in the
// output directory on every system, whatever the input says: not empty, not
// "." or "..", and without '/', '\\' (a separator on Windows), ':' (a drive
// or a stream on Windows) and NUL. Names of SDKs and packages come from the
// input and are checked with it before any path is built.
bool isSafeFileName(const std::string &name);

// True for the name of the installer package of an SDK of macOS in an old
// Xcode: MacOSX<digit>...pkg that is not a patch (MacOSX10.6.pkg,
// MacOSX10.4.Universal.pkg). What gen_sdk_package.sh copies.
bool isSdkPackageName(const std::string &name);

// True if a path of a disk image (from the root of the volume) is the archive
// of an SDK package of Xcode 1 and 2: Packages/<name>.pkg/Contents/
// Archive.pax.gz, also below Packages/Packages (Xcode 2.5), where <name> is a
// name that isSdkPackageName() accepts. 'name' receives it.
bool isSdkPackageArchive(const std::string &path, std::string &name);

// Classifies a path of the archive (with or without the "./").
Location classify(const std::string &path);

// True if a directory of a disk image (the path from the root of the volume)
// is, or is above, a place that has what the tool needs: the SDKs of a
// platform of the Xcode application, the libc++ headers and manual pages of
// its toolchain, and the installer packages (Packages) of the old images,
// with the Contents directory of the bundles of the SDKs.
// The walk of a disk image goes only into such directories.
bool mayContainSdk(const std::string &path);

} // namespace sdk

#endif // XC_SDK_GEN_SDK_PATH_H
