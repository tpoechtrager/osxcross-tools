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


#ifndef OSXCROSS_XC_PROJECT_BUILD_EXEC_ARCHIVE_H
#define OSXCROSS_XC_PROJECT_BUILD_EXEC_ARCHIVE_H

// The archive (.xcarchive) of a build with the action archive:
//
//   Info.plist
//   Products/    the content of DSTROOT
//   dSYMs/       the dSYM files of the targets
//
// Info.plist has ApplicationProperties if Products has one app in
// Applications and nothing else (measured with Xcode 27.3).

#include <string>
#include <vector>

#include "exec/executor.h"

namespace exec {

// Writes the archive of the targets to path, which gets ".xcarchive" if it
// has no such suffix. An archive that is there is replaced; a directory that
// is not an archive and not empty is left alone, unlike with Xcode, which
// removes it. False with a message.
bool writeArchive(const std::vector<Target> &targets, const std::string &scheme,
                  std::string path, std::string &error);

} // namespace exec

#endif // OSXCROSS_XC_PROJECT_BUILD_EXEC_ARCHIVE_H
