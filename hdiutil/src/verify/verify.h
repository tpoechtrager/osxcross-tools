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

#ifndef OSXCROSS_HDIUTIL_VERIFY_VERIFY_H
#define OSXCROSS_HDIUTIL_VERIFY_VERIFY_H

// hdiutil verify: checks the checksums of a disk image.

#include <ostream>
#include <string>

namespace verify {

struct Options {
  Options() : quiet(false) {}

  std::string image;
  bool quiet;
};

// True if the checksums are those of the image. False with an empty 'error'
// after "... is INVALID" was printed, else with the reason why the image
// cannot be checked.
bool run(const Options &options, std::ostream &out, std::string &error);

} // namespace verify

#endif // OSXCROSS_HDIUTIL_VERIFY_VERIFY_H
