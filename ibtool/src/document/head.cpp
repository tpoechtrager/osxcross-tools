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

// What a document says it needs; nothing of it changes the output.
void readCapability(const Node &node, Problems &problems, bool ios) {
  Reader capability(node, problems);
  const std::string name = capability.text("name", "");
  const char *version = nullptr;
  if (name == "documents saved in the Xcode 8 format")
    version = "8.0";
  else if (ios && (name == "Named colors" ||
                   name == "Safe area layout guides"))
    version = "9.0";
  else if (ios && name == "System colors in document resources")
    version = "11.0";
  if (version)
    expect(capability, "minToolsVersion", version);
  else
    capability.refuse("name");
}

void readDependencies(const Node &node, Problems &problems, bool ios) {
  Reader dependencies(node, problems);
  for (const Node *child : node.getChildren()) {
    if (child->getName() == "deployment") {
      Reader deployment(*child, problems);
      expect(deployment, "identifier", ios ? "iOS" : "macosx");
    } else if (child->getName() == "plugIn") {
      Reader plugIn(*child, problems);
      expect(plugIn, "identifier",
             ios ? "com.apple.InterfaceBuilder.IBCocoaTouchPlugin"
                 : "com.apple.InterfaceBuilder.CocoaPlugin");
    } else if (child->getName() == "capability") {
      readCapability(*child, problems, ios);
    }
  }
}

void readIos(Reader &reader, Problems &problems, Head &head) {
  expect(reader, "version", "3.0");
  expect(reader, "targetRuntime", "iOS.CocoaTouch");
  expect(reader, "useAutolayout", "YES");
  expect(reader, "useTraitCollections", "YES");
  expect(reader, "propertyAccessControl", "none");
  reader.flag("launchScreen", false); // changes nothing
  head.safeAreas = reader.flag("useSafeAreas", false);
  head.colorMatched = reader.flag("colorMatched", false);
  if (const Node *dependencies = reader.child("dependencies", ""))
    readDependencies(*dependencies, problems, /*ios=*/true);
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
  if (head.ios) {
    readIos(reader, problems, head);
    return true;
  }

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
    readDependencies(*dependencies, problems, /*ios=*/false);
  return true;
}

} // namespace document
