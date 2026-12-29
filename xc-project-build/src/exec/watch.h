/***********************************************************************
 *  OSXCross xc-project-build                                          *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see xc-project-build/COPYING.               *
 ***********************************************************************/
#ifndef OSXCROSS_XC_PROJECT_BUILD_EXEC_WATCH_H
#define OSXCROSS_XC_PROJECT_BUILD_EXEC_WATCH_H

// The checks of a watch app of watchOS 2 and its extension in the products
// that embed them.

#include <string>
#include <vector>

namespace exec {

// builtin-validateEmbeddedBinary <embedded bundle> <Info.plist of the product>.
// False with the message that Xcode 27.3 gives for the same mistake. Other
// bundles pass.
bool runValidateEmbeddedBinary(const std::vector<std::string> &args,
                               std::string &error);

} // namespace exec

#endif // OSXCROSS_XC_PROJECT_BUILD_EXEC_WATCH_H
