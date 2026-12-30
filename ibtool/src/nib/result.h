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

#ifndef OSXCROSS_IBTOOL_NIB_RESULT_H
#define OSXCROSS_IBTOOL_NIB_RESULT_H

// What the compilation of a document for one system gives.

#include <string>
#include <vector>

#include "common/base/plist/plist.h"
#include "common/base/util/bytes.h"

namespace nib {

struct Nib {
  std::string name; // in a storyboard, without ".nib"
  util::Bytes data;
};

struct Result {
  std::vector<Nib> nibs;
  plist::Value info; // the Info.plist of a storyboard
};

} // namespace nib

#endif // OSXCROSS_IBTOOL_NIB_RESULT_H
