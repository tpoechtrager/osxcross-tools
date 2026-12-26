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

#ifndef OSXCROSS_XC_PROJECT_BUILD_EXEC_RESOURCES_H
#define OSXCROSS_XC_PROJECT_BUILD_EXEC_RESOURCES_H

// The steps of plan/resources.h.

#include <string>
#include <vector>

#include "settings/table.h"

namespace exec {

// builtin-xcstringstool compile --output-directory <dir> <catalog>
bool runStringCatalog(const std::vector<std::string> &args,
                      std::string &error);

// builtin-actool <catalog> --compile <dir> --app-icon <name>
// --output-partial-info-plist <file>: the icon, and a property list with the
// keys that the Info.plist gets for it.
bool runAppIcon(const std::vector<std::string> &args,
                const settings::Table &table, std::string &error);

} // namespace exec

#endif // OSXCROSS_XC_PROJECT_BUILD_EXEC_RESOURCES_H
