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
 *  exception for OpenSSL; see pkgbuild/COPYING.                       *
 ***********************************************************************/

#ifndef PKGBUILD_PROGRAM_COMPRESSION_H
#define PKGBUILD_PROGRAM_COMPRESSION_H

// --compression, --min-os-version and --large-payload.

#include <ostream>

#include "common/formats/package/component-package.h"
#include "program/options.h"

namespace program {

// The exit code of Apple's pkgbuild for these options.
const int CompressionExitCode = 64;

// Checks them and sets the compression and the minimum system version of
// 'settings'. False after the message was printed.
bool applyCompression(const Options &options,
                      package::ComponentSettings &settings, std::ostream &err);

// --large-payload needs a --min-os-version of 12.0 or later, also with
// --analyze. False after the message was printed.
bool checkLargePayload(const Options &options, std::ostream &err);

} // namespace program

#endif // PKGBUILD_PROGRAM_COMPRESSION_H
