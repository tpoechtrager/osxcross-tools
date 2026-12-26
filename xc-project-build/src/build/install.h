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


#ifndef OSXCROSS_XC_PROJECT_BUILD_BUILD_INSTALL_H
#define OSXCROSS_XC_PROJECT_BUILD_BUILD_INSTALL_H

// The settings of the actions that install: install, installhdrs and
// archive. With DEPLOYMENT_LOCATION = YES, which these actions set, a
// product is built in DSTROOT + INSTALL_PATH, or, with SKIP_INSTALL, in
// UNINSTALLED_PRODUCTS_DIR. The directory of the products (BUILT_PRODUCTS_DIR)
// then has a link to it.

#include <string>

#include "settings/table.h"

namespace build {

bool isInstallAction(const std::string &action);

// SYMROOT, OBJROOT, DSTROOT and SHARED_PRECOMPS_DIR of a scheme that
// installs, below ArchiveIntermediates/<scheme> in the derived data.
void pushArchiveDerivedData(const std::string &derivedDataPath,
                            const std::string &scheme,
                            settings::Table &table);

// The settings that the action decides, and TARGET_BUILD_DIR with
// DEPLOYMENT_LOCATION. hasProduct is false for an aggregate target.
void pushInstallSettings(const std::string &action, bool hasProduct,
                         settings::Table &table);

// Where a target finds the product of another one: in the directory of the
// products, which has a link for a product that is installed.
std::string getProductPath(const settings::Table &table);

} // namespace build

#endif // OSXCROSS_XC_PROJECT_BUILD_BUILD_INSTALL_H
