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
 *  exception for OpenSSL; see common/COPYING.                         *
 ***********************************************************************/


#ifndef OSXCROSS_COMMON_BASE_XML_ELEMENT_H
#define OSXCROSS_COMMON_BASE_XML_ELEMENT_H

// A tree of XML elements, read with the scanner of xml/scanner.h: elements
// with attributes and text. It is the reader of the table of contents of XAR
// archives and of the workspaces and schemes of Xcode.

#include <cstddef>
#include <string>
#include <utility>
#include <vector>

#include "common/base/xml/scanner.h"

namespace xml {

struct Element {
  std::string name;
  // The character data of the element, without that of its children, with
  // entities resolved and CDATA sections included.
  std::string text;
  // Name and value of each attribute, in the order of the document.
  std::vector<std::pair<std::string, std::string>> attributes;
  std::vector<Element> children;

  // The first child with this name, or null.
  const Element *findChild(const std::string &childName) const;

  // All children with this name, in document order.
  std::vector<const Element *> findChildren(const std::string &childName) const;

  // The value of the attribute. False if there is none; value is not changed
  // then. An empty value and a missing attribute differ.
  bool attribute(const std::string &attributeName, std::string &value) const;

  // The text without the white space around it.
  std::string trimmedText() const;
};

// Reads a document in UTF-8 (a byte order mark is skipped) with one root
// element. White space, comments and processing instructions may stand around
// it and between the elements; a DOCTYPE where settings.doctype allows it. The
// text of an element holds the character data around its children, with the
// predefined entities, numeric references and CDATA sections resolved; the
// encoding is not checked (see the scanner). Anything that is not well-formed
// is an error, such as tags that do not match, unknown entities or text
// outside of the root element. Elements nested deeper than settings.maxDepth
// and documents with more than settings.maxElements elements (if not 0) are
// refused, a tag after the root element too (the scanner checks these at the
// '<' of the tag).
//
// On success, root is the tree. Otherwise root is empty and 'error' says what
// went wrong; it is cleared at the start of every call.
bool parse(const char *data, size_t size, const Settings &settings,
           Element &root, Error &error);

} // namespace xml

#endif // OSXCROSS_COMMON_BASE_XML_ELEMENT_H
