/***********************************************************************
 *  OSXCross tools                                                     *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-or-later                          *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  as published by the Free Software Foundation; either version 2     *
 *  or (at your option) any later version; see macho-run/COPYING.      *
 ***********************************************************************/

#ifndef OSXCROSS_MACHO_RUN_MACHO_PLATFORM_H
#define OSXCROSS_MACHO_RUN_MACHO_PLATFORM_H

// The platform that an image is built for.

#include "cpu/memory.h"

// directory in build/macho-runtime/ of the C library image for the platform of
// the 64-bit program D (its LC_BUILD_VERSION or LC_VERSION_MIN_*). If that
// directory is not built, it returns ARCH, the runtime of iOS or of the iOS
// simulator, and sets *MISSING to the one that the program needs.
std::string systemDir64(const Bytes &d, const std::string &arch,
                        std::string *missing = nullptr);
// D is built for a platform other than macOS and Mac Catalyst. False without a
// platform load command.
bool forSimulatorOrDevice(const Bytes &d);
// D is built for a device other than a Mac: iOS, tvOS, watchOS or visionOS, not
// a simulator or Mac Catalyst (LC_BUILD_VERSION or LC_VERSION_MIN_*).
bool forEmbeddedDevice(const Bytes &d);
// D is built for macOS (not Mac Catalyst or a simulator).
bool forMacOS(const Bytes &d);
// D is built for macOS, Mac Catalyst or a simulator (LC_BUILD_VERSION or
// LC_VERSION_MIN_MACOSX).
bool forMacOrSimulator(const Bytes &d);

#endif // OSXCROSS_MACHO_RUN_MACHO_PLATFORM_H
