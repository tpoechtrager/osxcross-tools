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

#ifndef XC_SDK_GEN_EXTRACT_INSTALLED_H
#define XC_SDK_GEN_EXTRACT_INSTALLED_H

// The input from a directory: an Xcode that is installed (or a copy of it) or
// the Command Line Tools. The SDKs and the toolchain files that go into them
// are found by the paths that an .xip has, so the index, the plan and the
// router are those of the other inputs. The tree is walked twice, as a disk
// image is: the first time to find the SDKs, their aliases and the toolchain
// files, the second time to write the tarballs (the files are read by several
// threads at once).
//
// An Xcode is the application (Xcode.app, or any name that starts with Xcode
// and ends in .app) or its Contents/Developer directory. The Command Line
// Tools are the directory /Library/Developer/CommandLineTools or a copy of it
// (the directory with SDKs and usr), or a directory that has
// Library/Developer/CommandLineTools. Their SDKs and libc++ headers are read
// as the Command Line Tools .dmg has them, without manual pages.
//
// Every hard link is read as a file of its own. Symbolic links stay links and
// are not followed, and a file that the file system stores compressed is read
// through the file system.

#include <chrono>
#include <iosfwd>
#include <string>

#include "extract/report.h"
#include "extract/run.h"

namespace extract {

// Writes the SDKs of the directory 'path' (see processInput()).
bool processInstalled(const std::string &path, const RunOptions &options,
                      std::ostream &out, Reporter &report,
                      std::chrono::steady_clock::time_point started,
                      std::string &error);

} // namespace extract

#endif // XC_SDK_GEN_EXTRACT_INSTALLED_H
