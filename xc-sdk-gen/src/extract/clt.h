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

#ifndef XC_SDK_GEN_EXTRACT_CLT_H
#define XC_SDK_GEN_EXTRACT_CLT_H

// The Command Line Tools: a .dmg (UDIF, HFS+) with an installer package, a XAR
// archive of flat packages (or, for macOS 10.13, the flat packages as files of
// the volume). Each package is a directory of the table of
// contents with a Payload, a cpio archive (odc) in pbzx chunks (Xcode 8.0 and
// later) or gzip (older). The SDK of macOS is in a few of the packages, under
// Library/Developer/CommandLineTools/SDKs; the libc++ headers, for an SDK
// that has none of its own, are in the package of the executables, under
// Library/Developer/CommandLineTools/usr/include/c++/v1. Only these are read.
//
// This is what gen_sdk_package_tools_dmg.sh and gen_sdk_package_tools.sh do.
// The images before the tools of Xcode 8.2 install their headers into /usr and
// have no SDK; the tool says so. It takes an image for one with an SDK if a
// pbzx payload of its package has Library/Developer/CommandLineTools/SDKs in
// its first entries (the gzip and bzip2 payloads are not decoded), so the
// pbzx payloads of Xcode 8.0 and 8.1 without it are refused too.

#include <chrono>
#include <iosfwd>
#include <string>

#include "common/formats/archive/file-source.h"
#include "common/formats/archive/source.h"
#include "extract/report.h"
#include "extract/run.h"

namespace extract {

// True if the file is a disk image with a Command Line Tools installer
// package: a file "Command Line Tools*.pkg" or ".mpkg" in the root of the
// volume or in a directory in it, or the files "CLTools_*.pkg" in the root
// (the tools for macOS 10.13, a flat package for each part). It looks only at
// the names of the root and of the directories in it.
bool isCommandLineToolsImage(const archive::Source &file);

// The Command Line Tools have the SDK of macOS only: false with a message if
// a platform other than macOS is asked for (all platforms, which means the ones
// that the input has, and a listing are fine).
bool checkToolsPlatforms(const RunOptions &options, const std::string &path,
                         std::string &error);

bool processCommandLineTools(const archive::FileSource &file,
                             const std::string &path,
                             const std::string &fileName,
                             const RunOptions &options, std::ostream &out,
                             Reporter &report,
                             std::chrono::steady_clock::time_point started,
                             std::string &error);

} // namespace extract

#endif // XC_SDK_GEN_EXTRACT_CLT_H
