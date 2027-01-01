/***********************************************************************
 *  OSXCross tools                                                     *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-or-later                          *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  as published by the Free Software Foundation; either version 2     *
 *  or (at your option) any later version; see macho-run/COPYING.      *
 ***********************************************************************/

#ifndef OSXCROSS_MACHO_RUN_SUPPORT_PATH_H
#define OSXCROSS_MACHO_RUN_SUPPORT_PATH_H

// Paths: what a path of the program is on the host, the usual operations on
// paths, and a look at the start of a file.

#include <string>
#include <vector>

// The path on the host for the path 'path' of the program: without /private in
// front of /etc, /tmp and /var on a host that has no /private.
std::string hostPath(const std::string &path);
// The file to read for 'path', a result of hostPath. /etc/ssl/cert.pem has the
// root certificates on macOS; distributions keep them under other names. A call
// that writes, removes or renames must not get those.
std::string hostPathToRead(const std::string &path);
// /System/Library/Frameworks exists on every Mac, and programs look for it.
// 'dir' stands in for it from now on, unless the host has the directory.
extern const char *const FrameworksPath;
void provideFrameworksDirectory(const std::string &dir);
// Whether 'path' names that directory and another one stands in for it.
bool isFrameworksPath(const std::string &path);
std::string abspath(const std::string &p); // like Python's os.path.abspath
// without symbolic links; abspath for a missing file
std::string realPath(const std::string &p);
std::string dirnameOf(const std::string &p); // like os.path.dirname

// The absolute path of the running loader ("" when unknown): /proc/self/exe on
// Linux, _NSGetExecutablePath on macOS, sysctl on FreeBSD.
std::string selfExePath();
// 'b' when it starts with a slash, else 'b' below the directory 'a'.
std::string joinPath(const std::string &a, const std::string &b);

// Mach-O files, thin or universal, in either byte order.
bool isMachO(const std::string &path);
// The words of the #! line of the file 'path', split as Darwin splits them: at
// blanks, up to a '#'. False without such a line, or when it does not end in
// the first 512 bytes.
bool shebangWords(const std::string &path, std::vector<std::string> &words);

#endif // OSXCROSS_MACHO_RUN_SUPPORT_PATH_H
