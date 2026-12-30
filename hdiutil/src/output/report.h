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
 *  exception for OpenSSL; see hdiutil/COPYING.                       *
 ***********************************************************************/

#ifndef OSXCROSS_HDIUTIL_OUTPUT_REPORT_H
#define OSXCROSS_HDIUTIL_OUTPUT_REPORT_H

// What the verbs that write an image print.

#include <cstdint>
#include <ostream>
#include <string>

#include "common/formats/diskimage/image-output.h"

namespace output {

// 'path' with ".dmg" added unless it ends in it, in any case.
std::string addExtension(const std::string &path);

// The progress of -puppetstrings, one line for each percent.
class Progress {
public:
  explicit Progress(std::ostream &out) : out(out), last(-1) {}

  // (0, 0): the line in front of the work whose length is not known yet.
  void report(uint64_t done, uint64_t total);
  // Calls report() of this object.
  diskimage::Progress callback();

private:
  std::ostream &out;
  int last;
};

// "created: <path>", or with 'plist' a property list with the path.
void printCreated(std::ostream &out, const std::string &image, bool plist);

} // namespace output

#endif // OSXCROSS_HDIUTIL_OUTPUT_REPORT_H
