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
 *  exception for OpenSSL; see ibtool/COPYING.                         *
 ***********************************************************************/

#ifndef OSXCROSS_IBTOOL_OUTPUT_PRODUCTS_H
#define OSXCROSS_IBTOOL_OUTPUT_PRODUCTS_H

// The files and folders that the results of the systems of a document give.

#include <string>
#include <vector>

#include "common/base/util/publisher.h"
#include "nib/result.h"
#include "target/target.h"

namespace output {

struct Compiled {
  Compiled() : platform(target::MACOS) {}

  target::Platform platform;
  target::Version runtime;
  nib::Result result;
};

// Drops each result that equals the one before it.
void removeRepeated(std::vector<Compiled> &results);

// Whether the results make one storyboard: each name of a NIB is one of a
// file, no two differ only in case, and every system has the same names and
// the same Info.plist. False with the reason.
bool checkStoryboard(const std::vector<Compiled> &results, std::string &error);

// Whether each result of a XIB has its one NIB. False with the reason.
bool checkXib(const std::vector<Compiled> &results, std::string &error);

// The size of the content of all of these.
size_t getSize(const std::vector<util::Publisher::File> &files,
               const std::vector<util::Publisher::Folder> &folders);

// The NIB of a XIB at 'path': one file, or with several results a folder with
// a file for each.
void addXib(const std::string &path, const std::vector<Compiled> &results,
            std::vector<util::Publisher::File> &files,
            std::vector<util::Publisher::Folder> &folders);

// The compiled storyboard at 'path', without StringsFiles.plist.
util::Publisher::Folder
makeStoryboard(const std::string &path, const std::vector<Compiled> &results);

} // namespace output

#endif // OSXCROSS_IBTOOL_OUTPUT_PRODUCTS_H
