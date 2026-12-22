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
 *  exception for OpenSSL; see pkgutil/COPYING.                        *
 ***********************************************************************/

#ifndef PKGUTIL_FILES_PAYLOAD_H
#define PKGUTIL_FILES_PAYLOAD_H

#include <ostream>
#include <string>

namespace files {

// "pkgutil --payload-files <package>": the paths in the cpio archives of
// the Payload members, one per line in the order of the archives (the
// components in the order of the table), each as the archive has it ("."
// first). A package without a Payload gives no output. A path that cannot be
// opened as a package gives "Could not open package to list files:
// <path>" on 'err' and status 1.
int listPayloadFiles(const std::string &path, std::ostream &out,
                     std::ostream &err);

} // namespace files

#endif // PKGUTIL_FILES_PAYLOAD_H
