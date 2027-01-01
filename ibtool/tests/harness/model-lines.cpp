/***********************************************************************
 *  OSXCross tools                                                     *
 *  Copyright (C) 2027 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see ibtool/COPYING.                         *
 ***********************************************************************/

#include "harness/model-lines.h"

#include <algorithm>

namespace harness {

namespace {

void addValues(const std::string &name, const plist::Value &value,
               std::vector<std::string> &lines) {
  if (!value.isDict()) {
    lines.push_back("info " + name + " " + value.string);
    return;
  }
  // A dictionary is a line of its own too: Apple's tool writes empty ones.
  lines.push_back("info " + name + " {}");
  for (size_t i = 0; i < value.size(); ++i)
    addValues(name + "/" + value.keys[i], value.values[i], lines);
}

} // unnamed namespace

std::vector<std::string> describeModel(const uikit::Storyboard &storyboard) {
  std::vector<std::string> lines;
  for (const uikit::Archive &archive : storyboard.archives)
    lines.push_back("nib " + archive.name);
  const plist::Value info = storyboard.makeInfo();
  for (size_t i = 0; i < info.size(); ++i)
    addValues(info.keys[i], info.values[i], lines);
  std::sort(lines.begin(), lines.end());
  return lines;
}

} // namespace harness
