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

#ifndef OSXCROSS_XC_PROJECT_BUILD_EXPORTING_OUTPUT_H
#define OSXCROSS_XC_PROJECT_BUILD_EXPORTING_OUTPUT_H

// The files of an export: the .ipa, the property lists beside it and how they
// are put into the export directory.

#include <cstdint>
#include <functional>
#include <string>

#include "common/base/plist/plist.h"
#include "exporting/archive.h"
#include "exporting/options.h"
#include "exporting/sign.h"

namespace exporting {

// Writes the files, directories and links below 'root' into a ZIP archive, in
// the order of their names, with 'time' for all of them.
bool writeZip(const std::string &root, const std::string &path, int64_t time,
              std::string &error);

// DistributionSummary.plist, for the output with this name.
plist::Value makeSummary(const std::string &name, const SignResult &result);

// ExportOptions.plist: the options as they were used.
plist::Value makeResolvedOptions(const ExportOptions &options,
                                 const SignResult &result);

// manifest.plist for installing an app from a web server.
plist::Value makeManifest(const ExportOptions &options,
                          const BundleInfo &info, const std::string &title);

// rename() of the C library, which the tests replace.
typedef std::function<int(const char *, const char *)> Rename;

// Moves every entry of the directory 'from' into 'to'. A file or an app
// bundle of the same name is replaced; anything else there is an error. After
// a failure, 'to' is as it was. 'backup' is an empty directory on the same
// file system for the replaced entries. If one of them cannot be put back,
// 'keepBackup' is set and the error names them: the backup directory must
// then be kept.
bool publish(const std::string &from, const std::string &to,
             const std::string &backup, bool &keepBackup, std::string &error,
             const Rename &move = Rename());

} // namespace exporting

#endif // OSXCROSS_XC_PROJECT_BUILD_EXPORTING_OUTPUT_H
