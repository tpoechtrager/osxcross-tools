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


#ifndef OSXCROSS_COMMON_TESTS_HARNESS_XML_DUMP_H
#define OSXCROSS_COMMON_TESTS_HARNESS_XML_DUMP_H

// A one-line text of an XML tree, for tests that compare whole documents:
//   name[attribute=value]...{child,child}"text"
// Backslash, control characters and the bytes from 0x7F on are written as
// \xNN, except \n, \t and \r.

#include <string>

namespace harness {

inline std::string escapeXmlDump(const std::string &text) {
  static const char Digits[] = "0123456789abcdef";
  std::string out;

  for (char c : text) {
    const unsigned char byte = static_cast<unsigned char>(c);

    if (c == '\n') {
      out += "\\n";
    } else if (c == '\t') {
      out += "\\t";
    } else if (c == '\r') {
      out += "\\r";
    } else if (byte < 0x20 || byte >= 0x7f || c == '\\') {
      out += "\\x";
      out += Digits[byte >> 4];
      out += Digits[byte & 15];
    } else {
      out += c;
    }
  }

  return out;
}

// Element is a type with the members name, text, attributes (pairs of name
// and value, in order) and children.
template <typename Element>
std::string dumpXml(const Element &element) {
  std::string out = escapeXmlDump(element.name);

  for (const auto &attribute : element.attributes)
    out += "[" + escapeXmlDump(attribute.first) + "=" +
           escapeXmlDump(attribute.second) + "]";

  if (!element.children.empty()) {
    out += "{";

    for (size_t i = 0; i < element.children.size(); ++i)
      out += (i ? "," : "") + dumpXml(element.children[i]);

    out += "}";
  }

  if (!element.text.empty())
    out += "\"" + escapeXmlDump(element.text) + "\"";

  return out;
}

} // namespace harness

#endif // OSXCROSS_COMMON_TESTS_HARNESS_XML_DUMP_H
