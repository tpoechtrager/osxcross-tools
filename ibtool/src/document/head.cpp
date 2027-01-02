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
  else if (!ios && name == "box content view")
    version = "7.0";
  else if (ios && (name == "Named colors" ||
                   name == "Safe area layout guides"))
    version = "9.0";
  else if (ios && name == "System colors in document resources")
    version = "11.0";
  else if (ios && name == "Aspect ratio constraints")
    version = "5.1";
  else if (ios && (name == "Constraints to layout margins" ||
                   name == "Alignment constraints to the first baseline"))
    version = "6.0";
  else if (ios && name == "Stack View standard spacing")
    version = "9.0";
  else if (ios && name == "collection view cell content view")
    version = "11.0";
  else if (ios && name == "Image references")
    version = "12.0";
  // Of macOS, measured with a XIB that has nothing of what they announce,
  // which is checked where it is used.
  else if (!ios && name == "System colors introduced in macOS 10.14")
    version = "10.0";
  else if (!ios && name == "Named colors")
    version = "9.0";
  else if (!ios && name == "the Touch Bar")
    version = "8.1";
  else if (!ios &&
           (name == "Search Toolbar Item" || name == "Image references" ||
            name == "NSView safe area layout guides"))
    version = "12.0";
  else if (!ios && name == "Alignment constraints to the first baseline")
    version = "6.0";
  if (version)
    capability.expect("minToolsVersion", version);
  else
    capability.refuse("name");
}

void readPlugIn(const Node &node, Problems &problems, bool ios) {
  Reader plugIn(node, problems);
  // These change nothing without their classes, which are checked where they
  // are used.
  const std::string identifier = plugIn.text("identifier", "");
  if (ios ? identifier != "com.apple.InterfaceBuilder.IBCocoaTouchPlugin"
          : identifier != "com.apple.InterfaceBuilder.CocoaPlugin" &&
                identifier != "com.apple.InterfaceBuilder.CocoaDFRPlugin" &&
                identifier != "com.apple.WebKitIBPlugin" &&
                identifier != "com.apple.WebKit2IBPlugin")
    plugIn.refuse("identifier");
}

void readDependencies(const Node &node, Problems &problems, bool ios) {
  Reader dependencies(node, problems);
  for (const Node *child : node.getChildren()) {
    if (child->getName() == "deployment") {
      Reader deployment(*child, problems);
      deployment.expect("identifier", ios ? "iOS" : "macosx");
    } else if (child->getName() == "plugIn") {
      readPlugIn(*child, problems, ios);
    } else if (child->getName() == "capability") {
      readCapability(*child, problems, ios);
    }
  }
}

// Numbers with dots between them, as "23504" or "14490.70".
void readToolsVersion(Reader &reader, Head &head) {
  const std::string version = reader.text("toolsVersion", "");
  size_t at = 0, parts = 0;
  for (;;) {
    const size_t dot = version.find('.', at);
    const std::string part = version.substr(at, dot - at);
    int64_t number = 0;
    if (part.empty() || part.size() > 9 ||
        part.find_first_not_of("0123456789") != std::string::npos ||
        !parseInteger(part, number) || ++parts > 3) {
      reader.refuse("toolsVersion");
      return;
    }
    if (parts == 1)
      head.toolsVersion = number;
    if (dot == std::string::npos)
      break;
    at = dot + 1;
  }
  head.hasToolsVersion = true;
  head.toolsMinorVersion = parts > 1;
}

// The fonts of the project that the editor has seen: an <array> of names for
// each file. --auto-activate-custom-fonts lists the files in the partial
// Info.plist. For several files Apple's order does not follow from the
// document.
void readCustomFonts(const Node &node, Problems &problems, Head &head) {
  Reader fonts(node, problems);
  bool first = true;
  for (const Node *file : node.getChildren()) {
    if (file->getName() != "array")
      continue;
    Reader array(*file, problems);
    if (!first) {
      array.refuseElement("Several font files in <customFonts> are not "
                          "supported.");
      return;
    }
    first = false;
    head.customFont = array.text("key", "");
    bool named = false;
    for (const Node *name : file->getChildren())
      if (name->getName() == "string") {
        Reader(*name, problems).content();
        named = true;
      }
    // Apple fails on a file without a font.
    if (head.customFont.empty() || !named)
      array.refuseElement("A font file without a name or without fonts is not "
                          "supported.");
  }
}

void readIos(Reader &reader, Problems &problems, Head &head) {
  reader.expect("version", "3.0");
  reader.expect("targetRuntime", "iOS.CocoaTouch");
  reader.expect("useAutolayout", "YES");
  // A document from before size classes does not have it. A storyboard without
  // size classes compiles to the same with and without it.
  if (reader.has("useTraitCollections"))
    reader.expect("useTraitCollections", "YES");
  reader.expect("propertyAccessControl", "none");
  head.launchScreen = reader.flag("launchScreen", false);
  head.safeAreas = reader.flag("useSafeAreas", false);
  head.colorMatched = reader.flag("colorMatched", false);
  if (const Node *dependencies = reader.child("dependencies", ""))
    readDependencies(*dependencies, problems, /*ios=*/true);
  if (const Node *fonts = reader.child("customFonts", "customFonts"))
    readCustomFonts(*fonts, problems, head);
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
  head.autolayout = reader.has("useAutolayout");
  if (head.autolayout)
    reader.expect("useAutolayout", "YES");
  if (reader.has("toolsVersion"))
    readToolsVersion(reader, head);
  // Both give the same output (sweep: no change).
  const Choice access[] = {{"none", 0}, {"localizable", 1}, {nullptr, 0}};
  reader.choice("propertyAccessControl", access, 0);
  if (reader.has("customObjectInstantitationMethod")) {
    reader.expect("customObjectInstantitationMethod", "direct");
    head.direct = true;
  }
  // Apple's ibtool makes the views of a storyboard like those of a "direct"
  // XIB.
  if (head.storyboard)
    head.direct = true;

  if (const Node *dependencies = reader.child("dependencies", ""))
    readDependencies(*dependencies, problems, /*ios=*/false);
  return true;
}

} // namespace document
