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

// What Apple's ibtool does with documents of old editors.

#include "uikit/editor-versions.h"

#include <cstdint>
#include <string>

#include "document/reader.h"

namespace uikit {

namespace {

// The number in front of the first dot, or 0.
int64_t getMajorVersion(const std::string *version) {
  int64_t number = 0;
  if (version)
    for (const char c : *version) {
      if (c < '0' || c > '9' || number > 1000000)
        break;
      number = number * 10 + (c - '0');
    }
  return number;
}

} // unnamed namespace

// Apple's ibtool compiles a document of an old editor in other ways, such as
// other colors and fonts of buttons up to version 3600 of the plugIn, and
// adds layout guides below tools version 11200 although the document uses safe
// areas.
void checkEditorVersion(const document::Document &document,
                        const document::Head &head,
                        document::Problems &problems) {
  const document::Node &root = document.getRoot();
  const int64_t tools =
      getMajorVersion(document::findValue(root, "toolsVersion"));
  if (head.safeAreas && tools && tools < 11200)
    problems.add(root, "A document with safe areas and a toolsVersion below "
                       "11200 is not supported.");
  int64_t plugIn = 0;
  for (const document::Node *dependencies : root.getChildren())
    if (dependencies->getName() == "dependencies")
      for (const document::Node *node : dependencies->getChildren())
        if (node->getName() == "plugIn")
          plugIn = getMajorVersion(document::findValue(*node, "version"));
  // The lowest version that was measured to compile like a current one.
  if (plugIn < 6000)
    problems.add(root, "A document without the <plugIn> of the Cocoa Touch "
                       "editor, version 6000 or later, is not supported.");
}

} // namespace uikit
