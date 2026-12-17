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

#ifndef OSXCROSS_CODESIGN_TESTS_HARNESS_BUNDLES_H
#define OSXCROSS_CODESIGN_TESTS_HARNESS_BUNDLES_H

// Bundles for the tests, made of the Mach-O fixtures, and the independent
// checker tests/scripts/csbundle.py.

#include <string>

#include "test-framework/process.h"

namespace harness {

// Writes an Info.plist with CFBundleIdentifier and CFBundleExecutable.
void writeInfoPlist(const std::string &path, const std::string &identifier,
                    const std::string &executable);

// ut::tmpDir()/App.app, a macOS app:
//
//   Contents/Info.plist, PkgInfo, MacOS/App (arm64-exe), MacOS/helper
//   (x86_64-exe), Resources/a.txt, Resources/link -> a.txt,
//   Resources/en.lproj/Localizable.strings, Resources/.DS_Store,
//   Frameworks/Lib.framework (versioned, arm64-dylib) and
//   PlugIns/Plugin.bundle (arm64-bundle)
std::string makeMacApp();

// ut::tmpDir()/Ppc.app, a Mac OS X app of PowerPC files:
//
//   Contents/Info.plist, MacOS/Ppc (universal-ppc: ppc and i386),
//   MacOS/helper (ppc64-exe), Resources/a.txt,
//   Frameworks/Lib.framework (versioned, ppc-dylib) and
//   PlugIns/Plugin.bundle (ppc-bundle)
std::string makePowerPCApp();

// ut::tmpDir()/Mobile.app, an iOS app without Contents/: Info.plist,
// Mobile (arm64-ios), Assets.car, Base.lproj/Main.strings and
// Frameworks/Shallow.framework (Shallow, Info.plist).
std::string makeShallowApp();

struct BundleCheck {
  ut::RunResult process;
  std::string files2; // the sorted keys, joined by ","
  std::string files;
  std::string errors;
};

// Runs csbundle.py for a bundle with this content directory, main
// executable and Info.plist.
BundleCheck checkBundle(const std::string &content,
                        const std::string &executable,
                        const std::string &infoPlist);

} // namespace harness

#endif // OSXCROSS_CODESIGN_TESTS_HARNESS_BUNDLES_H
