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

#ifndef OSXCROSS_MACHO_RUN_SYSCALLS_SYSTEM_PROC_FILES_H
#define OSXCROSS_MACHO_RUN_SYSCALLS_SYSTEM_PROC_FILES_H

// The files of /proc and /sys that the answers about the host come from.

#include <cstdint>
#include <string>
#include <vector>

#ifdef __linux__
// The first MiB of a file, empty when it cannot be read.
std::string readFile(const std::string &path);
// As readFile, for a file about the CPUs that does not change while the program
// runs: it is read once. Called with the lock of the loader.
const std::string &constantFile(const std::string &path);
uint64_t constantNumber(const std::string &path);
uint64_t readNumber(const std::string &path, uint64_t def = 0);
// The value of "Key:   123 kB" in /proc/meminfo style text, in bytes.
uint64_t keyKb(const std::string &text, const char *key);
// The value of the line "key value" in text such as /proc/vmstat.
uint64_t vmstat(const std::string &text, const char *key);
// "0-3,6,8-9" as a list of CPU numbers.
std::vector<int> parseList(const std::string &s);
#endif

#endif // OSXCROSS_MACHO_RUN_SYSCALLS_SYSTEM_PROC_FILES_H
