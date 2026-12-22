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

#ifndef OSXCROSS_COMMON_PCH_STANDARD_H
#define OSXCROSS_COMMON_PCH_STANDARD_H

// The precompiled header of the tools and the libraries of common/ (see
// build-pch.sh). Only standard headers that many sources include: a header of
// ours would build everything again with every change. <iostream> is left out,
// since it adds an initializer to each object.
//
// No source includes this file, and the tests are built without it, so every
// source still has to include what it uses.

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cerrno>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <utility>
#include <vector>

#endif // OSXCROSS_COMMON_PCH_STANDARD_H
