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

#ifndef XC_SDK_GEN_EXTRACT_DMG_H
#define XC_SDK_GEN_EXTRACT_DMG_H

// The input from a disk image (.dmg) of an Xcode: a UDIF container with an
// HFS+ volume in it. Signature checking adds a preliminary walk for the
// executable, Info.plist and CodeResources. The next two walks find the
// SDKs and the toolchain files that go into them and then write
// the tarballs (the files are read by several threads at once).
//
// Old images (Xcode 3 and earlier) have no Platforms directory; their SDKs are
// installer packages. Those of Xcode 3 are files, which are copied as they
// are, like gen_sdk_package.sh does. Those of Xcode 1 and 2 are bundles with
// an archive, which are read (pax-packages.h). The installer of Xcode 4 for
// Lion is in lion.h.

#include <chrono>
#include <iosfwd>
#include <string>

#include "common/formats/archive/file-source.h"
#include "common/formats/archive/source.h"
#include "extract/report.h"
#include "extract/run.h"

namespace extract {

// True if the file ends with the trailer of a UDIF image.
bool isDiskImage(const archive::Source &file);

bool processDiskImage(const archive::FileSource &file, const std::string &path,
                      const std::string &fileName, const RunOptions &options,
                      std::ostream &out, Reporter &report,
                      std::chrono::steady_clock::time_point started,
                      std::string &error);

} // namespace extract

#endif // XC_SDK_GEN_EXTRACT_DMG_H
