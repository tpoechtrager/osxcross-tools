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

// The lowest toolsVersion that was measured to compile like a current one;
// 11001 did not.
const int64_t FirstCurrentTools = 11050;

// Whether the element is a view that an old editor leaves without a frame if
// it has no <rect>: Apple's ibtool then writes none.
bool needsFrame(const document::Node &node) {
  const std::string &name = node.getName();
  if (name == "view")
    return node.getKey() == "contentView";
  return name == "tableViewCellContentView" || name == "refreshControl" ||
         name == "toolbar";
}

// Whether a <color> of a storyboard is written otherwise if the editor is old:
// every color with components or a name but those of sRGB and of the device.
bool isOldColor(const document::Node &color) {
  if (document::findValue(color, "systemColor") ||
      document::findValue(color, "cocoaTouchSystemColor"))
    return false;
  const std::string *space = document::findValue(color, "colorSpace");
  const std::string *custom = document::findValue(color, "customColorSpace");
  if ((space && *space == "deviceRGB") || (custom && *custom == "sRGB"))
    return false;
  return document::findValue(color, "name") ||
         document::findValue(color, "white") ||
         document::findValue(color, "red");
}

// The elements of a document of an old editor that are not written like those
// of a current one.
void checkOldElements(const document::Node &node, const document::Head &head,
                      document::Problems &problems) {
  // Named colors are only used by their names.
  if (node.getName() == "resources")
    return;
  if (needsFrame(node) && !document::findChild(node, "rect", "frame"))
    problems.add(node, "<" + node.getName() +
                           "> without a <rect> is not supported with a "
                           "toolsVersion below 11050.");
  if (head.storyboard && head.colorMatched && node.getName() == "color" &&
      isOldColor(node))
    problems.add(node, "A <color> of this kind in a storyboard is not "
                       "supported with a toolsVersion below 11050.");
  for (const document::Node *child : node.getChildren())
    checkOldElements(*child, head, problems);
}

} // unnamed namespace

// Apple's ibtool compiles a document of an old editor in other ways: other
// colors and fonts of buttons up to version 3600 of the plugIn; below
// toolsVersion 11050 layout guides although the document uses safe areas, no
// frames for some views without a <rect> and other colors in storyboards. It
// writes nothing for a document without a toolsVersion.
void checkEditorVersion(const document::Document &document,
                        const document::Head &head,
                        document::Problems &problems) {
  const document::Node &root = document.getRoot();
  const int64_t tools =
      getMajorVersion(document::findValue(root, "toolsVersion"));
  if (!tools)
    problems.add(root, "A document without a toolsVersion is not supported.");
  else if (tools < FirstCurrentTools) {
    if (head.safeAreas)
      problems.add(root, "A document with safe areas and a toolsVersion below "
                         "11050 is not supported.");
    checkOldElements(root, head, problems);
  }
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
