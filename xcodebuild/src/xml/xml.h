/***********************************************************************
 *  OSXCross xcodebuild                                                *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see xcodebuild/COPYING.                     *
 ***********************************************************************/


#ifndef OSXCROSS_XCODEBUILD_XML_XML_H
#define OSXCROSS_XCODEBUILD_XML_XML_H

// A small XML reader for the files of Xcode that are plain XML and not
// property lists: contents.xcworkspacedata and .xcscheme files.
//
// It reads elements, attributes and character data into a tree. The XML
// declaration, processing instructions, comments and a DOCTYPE without an
// internal subset are skipped. Character data knows the five predefined
// entities, numeric character references and CDATA sections. Namespaces
// and the validity of names beyond their characters are not checked.

#include <string>
#include <utility>
#include <vector>

namespace xml {

struct Element {
  std::string name;
  std::vector<std::pair<std::string, std::string>> attributes;
  std::vector<Element> children;
  std::string text; // the character data directly in this element

  // The value of an attribute; empty if there is none.
  std::string getAttribute(const std::string &attributeName) const;
  bool hasAttribute(const std::string &attributeName) const;
  // The first child element of that name, or nullptr.
  const Element *getChild(const std::string &childName) const;
  // All child elements of that name, in document order.
  std::vector<const Element *> getChildren(const std::string &childName) const;
};

// Reads a document with one root element. Expects UTF-8; a byte order mark
// is skipped. On an error, returns false and sets error to a message with
// the line number.
bool parse(const std::string &text, Element &root, std::string &error);

} // namespace xml

#endif // OSXCROSS_XCODEBUILD_XML_XML_H
