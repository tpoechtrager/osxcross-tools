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

#ifndef PKGUTIL_FILES_FLATTEN_H
#define PKGUTIL_FILES_FLATTEN_H

#include <ostream>
#include <string>

namespace files {

// "pkgutil --flatten <directory> <package>": writes the tree of the directory
// as a flat package (a XAR archive) with the members stored (not compressed)
// and SHA-1 checksums, so that the memory does not depend on the size of the
// files (except those in a Scripts directory, see below). Each name is read
// through the directory it is in and no symbolic link is followed; an
// existing package is replaced. The package must not be inside the directory.
// A directory named "Scripts", at any depth, becomes one member of the same
// name: a gzip compressed cpio archive of what is in it, as Apple's tool
// writes it, with the owner 0:0 (Apple's: that of the files). A symbolic link
// of that name is refused, and so are files of more than 1 GiB in one, which
// are compressed in memory. A FIFO, socket or device is refused anywhere
// (Apple's tool stores an entry for it and hangs on a FIFO in Scripts).
// Apple's tool writes more metadata (the numbers and names of the owner and
// group, ctime and atime, device and inode) and compresses with bzip2; this
// tool writes the type, name, mode, mtime and, for a symbolic link, the
// target. Hard links become copies (Apple's tool stores them as links, which
// its own --expand cannot unpack), except in a Scripts archive, where they
// stay links as in Apple's. A name or link target that is not UTF-8 or has a
// character that XML 1.0 does not allow is refused with "pkgutil: ..." and
// the path, and no package is written. So is a Payload directory, at the top
// or in a directory at the top, since its files would be missing from the
// payload. So is a tree that archive::XarReader could not open again: nested
// deeper than archive::MaxXarDepth, with a table larger than
// archive::MaxXarTocSize or more than archive::MaxXarPathBytes of paths; or
// with more file data than "pkgutil --expand" writes (unpack::Limits).
// With 'full' ("pkgutil --flatten-full") the Payload directories of the
// components are packed again, see planComponents(). Their names and depth
// are not limited by the table.
// Other failures: "Could not open directory: <directory>" and "Could not open
// package for creation: <package>". The status of every failure is 1.
int flattenDirectory(const std::string &directory, const std::string &package,
                     bool full, std::ostream &out, std::ostream &err);

// Whether 'path' is the directory 'root' or below it. Both are absolute, with
// symbolic links resolved and '/' as the separator.
bool isInTree(const std::string &path, const std::string &root);

} // namespace files

#endif // PKGUTIL_FILES_FLATTEN_H
