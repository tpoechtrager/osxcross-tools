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

#include "document/design-names.h"
#include "document/reader.h"

namespace document {

namespace {

struct DesignAttribute {
  const char *element; // "*": of any element
  const char *attribute;
  // Only of an element with this parent in a document of iOS; null for any
  // element of any platform.
  const char *iosParent;
};

// "sweep" is report/2026-12-27/ibtool-gen/sweep.md, "options" a pair of
// documents in the reference of 2026-12-30.
const DesignAttribute DesignAttributes[] = {
    {"*", "userLabel", nullptr},               // sweep: no change
    // sweep: no change. Text fields of macOS depend on it.
    {"document", "toolsVersion", ""},
    {"document", "systemVersion", nullptr},    // sweep: no change
    {"plugIn", "version", nullptr},            // sweep: no change
    {"scene", "sceneID", nullptr},             // sweep: no change
    {"application", "sceneMemberID", nullptr}, // no id of a scene in any NIB
    // Measured on documents of iOS with Xcode 27.3.
    {"image", "width", "resources"},  // no change
    {"image", "height", "resources"}, // no change
};

} // unnamed namespace

bool isDesignAttribute(const std::string &element, const std::string &parent,
                       bool ios, const std::string &attribute) {
  for (const DesignAttribute &design : DesignAttributes)
    if (attribute == design.attribute &&
        (element == design.element || std::string("*") == design.element) &&
        (!design.iosParent || (ios && parent == design.iosParent)))
      return true;
  return false;
}

// What the text of an <attributedString> consists of.
bool isText(const Node &node) {
  static const char *const Names[] = {
      "fragment", "attributes", "string", "mutableString", "font",
      "color",    "paragraphStyle", "tabStops", "textTab", "shadow",
      "size",     "url"};
  for (const Node *child : node.getChildren()) {
    bool known = false;
    for (const char *name : Names)
      known = known || child->getName() == name;
    if (!known || !child->getID().empty() || !isText(*child))
      return false;
  }
  return true;
}

bool hasRuntime(const Node &node, const char *name) {
  const Node *root = &node;
  while (root->getParent())
    root = root->getParent();
  const std::string *runtime = findValue(*root, "targetRuntime");
  return runtime && *runtime == name;
}

// An object of a document of iOS of which Apple's ibtool writes the same with
// and without a canvas location (measured at 12.0, 15.0, 17.0 and 26.0).
bool isPlacedObject(const Node &node) {
  static const char *const Names[] = {
      "collectionView", "imageView", "label",    "scrollView",
      "stackView",      "tableView", "textView"};
  for (const char *name : Names)
    if (node.getName() == name)
      return hasRuntime(node, "iOS.CocoaTouch");
  return false;
}

// Notes of the author, which a document of macOS has as a text with fonts
// (measured: no change).
bool isUserComment(const Node &node) {
  if (node.getName() != "attributedString" || node.getKey() != "userComments" ||
      !isText(node))
    return false;
  return hasRuntime(node, "MacOSX.Cocoa");
}

bool isDesignElement(const Node &node) {
  if (isUserComment(node))
    return true;
  // The place of an object on the canvas of the editor (sweep: no change).
  // It was only seen in a scene and in an object of the document itself.
  if (node.getName() != "point" || node.getKey() != "canvasLocation" ||
      !node.getChildren().empty())
    return false;
  for (const auto &attribute : node.getAttributes())
    if (attribute.first != "key" && attribute.first != "x" &&
        attribute.first != "y")
      return false;
  const Node *parent = node.getParent();
  if (!parent)
    return false;
  if (parent->getName() == "scene")
    return true;
  return (parent->getName() == "menu" || parent->getName() == "window" ||
          parent->getName() == "view" ||
          parent->getName() == "customView" ||
          // The cells of iOS, measured with Xcode 27.3.
          parent->getName() == "tableViewCell" ||
          parent->getName() == "collectionViewCell" ||
          parent->getName() == "collectionReusableView" ||
          isPlacedObject(*parent)) &&
         parent->getParent() && parent->getParent()->getName() == "objects";
}

} // namespace document
