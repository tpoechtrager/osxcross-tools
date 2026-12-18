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

#ifndef OSXCROSS_COMMON_FORMATS_ARCHIVE_XML_H
#define OSXCROSS_COMMON_FORMATS_ARCHIVE_XML_H

// A small XML reader for the table of contents of XAR archives: a tree of
// elements with attributes and text. common/plist has an XML parser as
// well, but it only reads property lists and does not export its tokenizer.

#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace archive {

struct XmlNode {
  std::string name;
  // The character data of the element, without that of its children, with
  // entities resolved and CDATA sections included.
  std::string text;
  std::vector<std::pair<std::string, std::string>> attributes;
  std::vector<XmlNode> children;

  // The first child with this name, or null.
  const XmlNode *child(const std::string &childName) const;

  // The value of the attribute; false if there is none.
  bool attribute(const std::string &attributeName, std::string &value) const;

  // The text without the white space around it.
  std::string trimmedText() const;
};

// Parses a document in UTF-8 (a byte order mark is skipped). It accepts the
// XML declaration, comments, processing instructions, a DOCTYPE without
// declarations of its own, CDATA sections, the predefined entities and
// character references. Anything else that is not well-formed, such as
// mismatched tags, unknown entities or text outside of the root element,
// is an error. Elements nested deeper than 64 levels and documents with more
// than 'maxElements' elements are refused.
const size_t DefaultXmlMaxElements = 4u * 1000 * 1000;

bool parseXml(const uint8_t *data, size_t size, XmlNode &root,
              std::string &error,
              size_t maxElements = DefaultXmlMaxElements);

} // namespace archive

#endif // OSXCROSS_COMMON_FORMATS_ARCHIVE_XML_H
