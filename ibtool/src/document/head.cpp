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
    capability.expect("minToolsVersion", version);
  else
    capability.refuse("name");
}

void readDependencies(const Node &node, Problems &problems, bool ios) {
  Reader dependencies(node, problems);
  for (const Node *child : node.getChildren()) {
    if (child->getName() == "deployment") {
      Reader deployment(*child, problems);
      deployment.expect("identifier", ios ? "iOS" : "macosx");
    } else if (child->getName() == "plugIn") {
      Reader plugIn(*child, problems);
      plugIn.expect("identifier",
             ios ? "com.apple.InterfaceBuilder.IBCocoaTouchPlugin"
                 : "com.apple.InterfaceBuilder.CocoaPlugin");
    } else if (child->getName() == "capability") {
      readCapability(*child, problems, ios);
    }
  }
}

void readIos(Reader &reader, Problems &problems, Head &head) {
  reader.expect("version", "3.0");
  reader.expect("targetRuntime", "iOS.CocoaTouch");
  reader.expect("useAutolayout", "YES");
  reader.expect("useTraitCollections", "YES");
  reader.expect("propertyAccessControl", "none");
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

  reader.expect("version", "3.0");
  reader.expect("targetRuntime", "MacOSX.Cocoa");
  if (reader.has("useAutolayout"))
    reader.expect("useAutolayout", "YES");
  const std::string tools = reader.text("toolsVersion", "");
  if (!parseInteger(tools.substr(0, tools.find('.')), head.toolsVersion))
    head.toolsVersion = 0;
  // Both give the same output (sweep: no change).
  const Choice access[] = {{"none", 0}, {"localizable", 1}, {nullptr, 0}};
  reader.choice("propertyAccessControl", access, 0);
  if (reader.has("customObjectInstantitationMethod")) {
    reader.expect("customObjectInstantitationMethod", "direct");
    head.direct = true;
  }

  if (const Node *dependencies = reader.child("dependencies", ""))
    readDependencies(*dependencies, problems, /*ios=*/false);
  return true;
}

} // namespace document
