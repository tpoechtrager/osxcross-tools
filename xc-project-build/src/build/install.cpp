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


#include "build/install.h"

#include "common/base/util/file.h"

namespace build {

bool isInstallAction(const std::string &action) {
  return action == "install" || action == "installhdrs" || action == "archive";
}

void pushArchiveDerivedData(const std::string &derivedDataPath,
                            const std::string &scheme,
                            settings::Table &table) {
  const std::string path = settings::escapeValue(
      derivedDataPath + "/Build/Intermediates.noindex/ArchiveIntermediates/" +
      scheme);
  table.push("SYMROOT", path + "/BuildProductsPath");
  table.push("OBJROOT", path + "/IntermediateBuildFilesPath");
  table.push("DSTROOT", path + "/InstallationBuildProductsLocation");
  table.push("SHARED_PRECOMPS_DIR", path + "/PrecompiledHeaders");
}

void pushInstallSettings(const std::string &action, bool hasProduct,
                         settings::Table &table) {
  if (isInstallAction(action)) {
    table.push("DEPLOYMENT_LOCATION", "YES");
    table.push("DEPLOYMENT_POSTPROCESSING", "YES");
  }

  // A test bundle of an app stays in the app.
  if (!hasProduct || !table.isYes("DEPLOYMENT_LOCATION") ||
      !table.get("TEST_HOST").empty())
    return;

  if (table.isYes("SKIP_INSTALL") || table.get("INSTALL_PATH").empty())
    table.push("TARGET_BUILD_DIR",
               "$(UNINSTALLED_PRODUCTS_DIR)/$(PLATFORM_NAME)");
  else
    table.push("TARGET_BUILD_DIR", "$(INSTALL_ROOT)$(INSTALL_PATH)");

  table.push("TARGET_BUILD_DIR", "$(inherited:standardizepath)");
}

std::string getProductPath(const settings::Table &table) {
  return util::joinPath(table.get(table.isYes("DEPLOYMENT_LOCATION")
                                      ? "BUILT_PRODUCTS_DIR"
                                      : "TARGET_BUILD_DIR"),
                        table.get("FULL_PRODUCT_NAME"));
}

} // namespace build
