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

#ifndef PKGBUILD_PROGRAM_IDENTITY_H
#define PKGBUILD_PROGRAM_IDENTITY_H

// Identifier, version and install location of a package: from the options,
// else from the package of --prior, else from a single --component.

#include <ostream>
#include <string>

#include "common/formats/package/package-info.h"
#include "program/options.h"
#include "program/payload-source.h"

namespace program {

// Sets them in 'info', which has the install location of the components, and
// says what was taken from the prior package. 'prior' is null without
// --prior. Returns the message of an error, or an empty string.
std::string setIdentity(const Options &options, const PayloadSource &source,
                        const package::PackageInfo *prior,
                        package::PackageInfo &info, std::ostream &out);

} // namespace program

#endif // PKGBUILD_PROGRAM_IDENTITY_H
