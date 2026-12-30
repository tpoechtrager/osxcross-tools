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

#include "document/head.h"

#include <string>

#include "document/reader.h"

namespace document {

namespace {

// The value of 'attribute' has to be 'only'.
void expect(Reader &reader, const char *attribute, const char *only) {
  if (reader.text(attribute, "") != only)
    reader.refuse(attribute);
}

void readDependencies(const Node &node, Problems &problems) {
  Reader dependencies(node, problems);
  for (const Node *child : node.getChildren()) {
    if (child->getName() == "deployment") {
      Reader deployment(*child, problems);
      expect(deployment, "identifier", "macosx");
    } else if (child->getName() == "plugIn") {
      Reader plugIn(*child, problems);
      expect(plugIn, "identifier", "com.apple.InterfaceBuilder.CocoaPlugin");
    } else if (child->getName() == "capability") {
      Reader capability(*child, problems);
      expect(capability, "name", "documents saved in the Xcode 8 format");
      expect(capability, "minToolsVersion", "8.0");
    }
  }
}

} // unnamed namespace

bool readHead(const Document &document, Problems &problems, Head &head) {
  const Node &root = document.getRoot();
  if (root.getName() != "document") {
    problems.add("This is not an Interface Builder document.");
    return false;
  }
  Reader reader(root, problems);

  const std::string prefix = "com.apple.InterfaceBuilder3.";
  const std::string type = reader.text("type", "");
  head = Head();
  head.ios = type == prefix + "CocoaTouch.XIB" ||
             type == prefix + "CocoaTouch.Storyboard.XIB";
  head.storyboard = type == prefix + "Cocoa.Storyboard.XIB" ||
                    type == prefix + "CocoaTouch.Storyboard.XIB";
  if (!head.ios && !head.storyboard && type != prefix + "Cocoa.XIB") {
    reader.refuse("type");
    return false;
  }
  if (head.ios)
    return true;

  expect(reader, "version", "3.0");
  expect(reader, "targetRuntime", "MacOSX.Cocoa");
  expect(reader, "useAutolayout", "YES");
  // Both give the same output (sweep: no change).
  const Choice access[] = {{"none", 0}, {"localizable", 1}, {nullptr, 0}};
  reader.choice("propertyAccessControl", access, 0);
  if (reader.has("customObjectInstantitationMethod")) {
    expect(reader, "customObjectInstantitationMethod", "direct");
    head.direct = true;
  }

  if (const Node *dependencies = reader.child("dependencies", ""))
    readDependencies(*dependencies, problems);
  return true;
}

} // namespace document
