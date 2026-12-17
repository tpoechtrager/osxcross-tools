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

#ifndef XC_SDK_GEN_EXTRACT_RUN_H
#define XC_SDK_GEN_EXTRACT_RUN_H

// What is done for one .xip: open it, check it, make the index, plan the
// tarballs and write them (or list the SDKs).

#include <iosfwd>
#include <string>
#include <vector>

#include "extract/extractor.h"

namespace extract {

struct RunOptions {
  RunOptions() : list(false), force(false), verbose(false) {}

  ExtractOptions extract;
  std::vector<std::string> platforms; // directory names ("MacOSX")
  bool list;
  bool force;
  bool verbose;
};

// Processes one input. The listing goes to 'out', progress and warnings to
// 'log'. If it fails, the tarballs that were started are deleted, and the
// reason is in 'error'.
bool processInput(const std::string &path, const RunOptions &options,
                  std::ostream &out, std::ostream &log, std::string &error);

} // namespace extract

#endif // XC_SDK_GEN_EXTRACT_RUN_H
