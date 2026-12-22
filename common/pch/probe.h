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
 *  exception for OpenSSL; see common/COPYING.                         *
 ***********************************************************************/

#ifndef OSXCROSS_COMMON_PCH_PROBE_H
#define OSXCROSS_COMMON_PCH_PROBE_H

#include <string>

// build-pch.sh looks for this header in the dependency file of probe.cpp.
bool isExpected(const std::string &text);

#endif // OSXCROSS_COMMON_PCH_PROBE_H
