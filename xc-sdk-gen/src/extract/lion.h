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

#ifndef XC_SDK_GEN_EXTRACT_LION_H
#define XC_SDK_GEN_EXTRACT_LION_H

// The App Store installer of Xcode 4.1 and 4.2 for Lion (installxcode_41_lion
// and the like): the volume has one file, InstallXcodeLion.pkg, a flat
// installer package. Its Payload is one gzip stream of a cpio archive, and in
// it Applications/Install Xcode.app/Contents/Resources/Packages has the
// installer packages of the SDKs (MacOSX10.6.pkg, MacOSX10.7.pkg). They are
// copied as they are, like the packages of Xcode 3.2, which is what
// gen_sdk_package.sh does with them.
//
// The stream is read once, with a memory that does not depend on its size.
// The packages (about 100 MB together) are written to files in the output
// directory while the payload is read, under temporary names, and renamed
// when the plan is known. A listing (--list) reads the payload too, for the
// sizes of the packages, and writes nothing.

#include <chrono>
#include <iosfwd>
#include <string>
#include <vector>

#include "common/formats/archive/file-source.h"
#include "common/formats/image/hfsplus.h"
#include "extract/report.h"
#include "extract/run.h"

namespace extract {

// Tries the files in the root of the volume as such an installer: the first
// one that is a flat package with a gzip payload that holds an application
// "Install Xcode.app" is read. 'recognized' tells if there was one; if not,
// nothing was done and the result is false without an error.
bool processLionInstaller(const image::HfsVolume &volume,
                          const std::vector<image::HfsEntry> &candidates,
                          const archive::FileSource &file,
                          const std::string &path,
                          const RunOptions &options, std::ostream &out,
                          Reporter &report,
                          std::chrono::steady_clock::time_point started,
                          bool &recognized, std::string &error);

} // namespace extract

#endif // XC_SDK_GEN_EXTRACT_LION_H
