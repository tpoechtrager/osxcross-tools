/***********************************************************************
 *  OSXCross tools                                                     *
 *  Copyright (C) 2027 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see ibtool/COPYING.                         *
 ***********************************************************************/

#ifndef OSXCROSS_IBTOOL_TESTS_UIKIT_COMPARE_DATA_H
#define OSXCROSS_IBTOOL_TESTS_UIKIT_COMPARE_DATA_H

#include <string>

// Compiles tests/data/<path> for the target and compares with Apple's output
// in tests/data/<path without extension>-<extension>@<target>.txt.
void compareData(const std::string &path, const char *device,
                 const char *target);

#endif // OSXCROSS_IBTOOL_TESTS_UIKIT_COMPARE_DATA_H
