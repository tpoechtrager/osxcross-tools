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


#ifndef OSXCROSS_XC_PROJECT_BUILD_EXEC_INSTALL_H
#define OSXCROSS_XC_PROJECT_BUILD_EXEC_INSTALL_H

// A product that is installed is built somewhere else than in the directory
// of the products, which has a link to it (src/build/install.h).

#include <string>

#include "settings/table.h"

namespace exec {

// Before a build: removes what is in the way at the place of the product in
// the directory of the products. A build that installs replaces what an
// earlier build made there with the link; other builds remove that link,
// which would make them write into the installed product. Only in a SYMROOT
// that a build created. False with a message on failure.
bool clearProductPath(const settings::Table &table, std::string &error);

// Before archive: removes the DSTROOT of an earlier archive of the scheme in
// its derived data, so that the archive has nothing that the project does not
// install any more. Another DSTROOT is left alone.
bool clearArchiveRoot(const settings::Table &table, std::string &error);

} // namespace exec

#endif // OSXCROSS_XC_PROJECT_BUILD_EXEC_INSTALL_H
