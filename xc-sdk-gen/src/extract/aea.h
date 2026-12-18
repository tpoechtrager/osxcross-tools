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

#ifndef XC_SDK_GEN_EXTRACT_AEA_H
#define XC_SDK_GEN_EXTRACT_AEA_H

// What is done for one .aea file (the form in which Xcode is published after
// 27.3): open it, make the index, plan the tarballs and write them (or list
// the SDKs), like run.h does for an .xip. The segments of the file are the
// chunks, and the Apple Archive in them replaces the cpio archive.

#include <chrono>
#include <iosfwd>
#include <string>

#include "common/formats/archive/file-source.h"
#include "common/formats/archive/source.h"
#include "extract/report.h"
#include "extract/run.h"

namespace extract {

// True if the file starts with the magic of an AEA file.
bool isAeaFile(const archive::Source &file);

bool processAea(const archive::FileSource &file, const std::string &path,
                const std::string &fileName, const RunOptions &options,
                std::ostream &out, Reporter &report,
                std::chrono::steady_clock::time_point started,
                std::string &error);

} // namespace extract

#endif // XC_SDK_GEN_EXTRACT_AEA_H
