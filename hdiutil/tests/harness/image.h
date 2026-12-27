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

#ifndef HDIUTIL_TESTS_HARNESS_IMAGE_H
#define HDIUTIL_TESTS_HARNESS_IMAGE_H

#include <string>

namespace harness {

// The listing of an image by common/tests/scripts/udif-check.py and then of
// its volume by hfs-check.py or apfs-check.py, which leaves the volume in
// ut::tmpDir() + "/volume.raw". Ends the test with a failure if one of them
// finds damage.
std::string listImage(const std::string &path);

} // namespace harness

#endif // HDIUTIL_TESTS_HARNESS_IMAGE_H
