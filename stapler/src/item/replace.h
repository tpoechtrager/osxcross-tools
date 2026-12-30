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
 *  exception for OpenSSL; see stapler/COPYING.                        *
 ***********************************************************************/

#ifndef OSXCROSS_STAPLER_ITEM_REPLACE_H
#define OSXCROSS_STAPLER_ITEM_REPLACE_H

// Writing a disk image or a package: the whole new file goes into a temporary
// file next to the old one, is checked and is then renamed over it, so that
// the old file is complete until the new one is.

#include <cstdint>
#include <functional>
#include <string>

#include "common/base/platform/platform.h"
#include "common/base/util/bytes.h"
#include "item/item.h"

namespace item {

// Whether two results of getFileInfo() show one file that was not changed:
// also not its mode, owner, group or number of names.
bool isSameFile(const platform::FileInfo &first,
                const platform::FileInfo &second);

// Whether the file at 'path' can be replaced: still the one that 'opened'
// describes, a regular file and no symbolic link, with one name, writable by
// its owner.
bool checkReplaceable(const std::string &path,
                      const platform::FileInfo &opened, Error &error);

// A name for a temporary file in 'directory' that nobody can guess.
bool makeTemporaryName(const std::string &directory, std::string &path,
                       Error &error);

// Reads the bytes of the old file.
typedef std::function<bool(uint64_t offset, uint8_t *data, size_t size)>
    ReadOld;

// Writes the new file: 'keep' bytes of the old one, then 'suffix'. 'check'
// checks the new file; the old one is replaced only if it returns true and
// the old one has not changed. 'info' is that of the old file when it was
// opened, which checkReplaceable() has accepted.
// 'release' closes what has the old file open, which Windows needs before the
// rename.
bool replaceFile(const std::string &path, const platform::FileInfo &info,
                 const ReadOld &read, uint64_t keep, const util::Bytes &suffix,
                 const std::function<bool(const std::string &temporary,
                                          Error &error)> &check,
                 const std::function<void()> &release, const Trust &trust,
                 Error &error);

// Calls trust.onStep, which tests use to make a step fail.
bool takeStep(const Trust &trust, const char *step, Error &error);

} // namespace item

#endif // OSXCROSS_STAPLER_ITEM_REPLACE_H
