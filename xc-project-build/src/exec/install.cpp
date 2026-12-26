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


#include "exec/install.h"

#include <cerrno>

#include "common/base/platform/platform.h"
#include "common/base/util/file.h"
#include "common/base/util/text.h"
#include "exec/build-directory.h"

namespace exec {

bool clearProductPath(const settings::Table &table, std::string &error) {
  const std::string name = table.get("FULL_PRODUCT_NAME");
  const std::string root = table.get("SYMROOT");
  const std::string dir = table.get("CONFIGURATION_BUILD_DIR");

  if (name.empty() || name == "." || name == ".." ||
      name.find('/') != std::string::npos ||
      !util::startsWith(dir + "/", root + "/") ||
      dir.find("/../") != std::string::npos || !isMarkedBuildDirectory(root))
    return true;

  const std::string path = util::joinPath(dir, name);
  const bool link = util::isSymlink(path);
  const bool installs =
      table.isYes("DEPLOYMENT_LOCATION") &&
      util::joinPath(table.get("TARGET_BUILD_DIR"), name) != path;

  if (installs ? link || !util::pathExists(path) : !link)
    return true;

  if (link ? platform::removeFile(path) : util::removeTree(path))
    return true;

  error = "unable to remove '" + path +
          "': " + platform::getErrorMessage(errno);
  return false;
}

bool clearArchiveRoot(const settings::Table &table, std::string &error) {
  const std::string symRoot = table.get("SYMROOT");
  const std::string path = table.get("DSTROOT");

  if (table.get("ACTION") != "archive" ||
      path != util::joinPath(util::getDirName(symRoot),
                             "InstallationBuildProductsLocation") ||
      !isMarkedBuildDirectory(symRoot) || util::removeTree(path))
    return true;

  error = "unable to remove '" + path +
          "': " + platform::getErrorMessage(errno);
  return false;
}

} // namespace exec
