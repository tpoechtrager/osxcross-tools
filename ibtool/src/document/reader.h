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

#ifndef OSXCROSS_IBTOOL_DOCUMENT_READER_H
#define OSXCROSS_IBTOOL_DOCUMENT_READER_H

// Typed access to one element. A malformed or unknown value is a problem of
// the document. Reading a value is a promise that it has its effect in the
// output or is refused.

#include <cstdint>
#include <string>

#include "document/document.h"
#include "document/problems.h"

namespace document {

struct Choice {
  const char *name; // null ends a list of choices
  int64_t value;
};

// A decimal number of up to 18 digits, with "-" or without.
bool parseInteger(const std::string &text, int64_t &value);

// A finite decimal number, such as "-0.5" or "1e-05".
bool parseNumber(const std::string &text, double &value);

// "<menu key=\"submenu\">"
std::string describe(const Node &node);

// For what another element reads and checks; neither counts as read. The value
// of the attribute, or null.
const std::string *findValue(const Node &node, const char *attribute);
// The first child of this name with this "key" ("" for none), or null.
const Node *findChild(const Node &node, const char *element, const char *key);

class Reader {
public:
  // The element and its "id" count as read now.
  Reader(const Node &node, Problems &problems);

  const Node &getNode() const { return node; }
  // Does not count as read.
  bool has(const char *attribute) const;

  std::string text(const char *attribute, const char *missing);
  bool flag(const char *attribute, bool missing);
  // A flag that the editor only writes if it is set: false without it, true
  // for "YES", and everything else is refused.
  bool yes(const char *attribute);
  int64_t integer(const char *attribute, int64_t missing);
  double number(const char *attribute, double missing);
  int64_t choice(const char *attribute, const Choice *choices,
                 int64_t missing);
  // The text inside of the element, with all white space.
  std::string content();
  // A text that is the attribute 'key' or, with line breaks or control
  // characters, the text of <string key="key">, which can be base64.
  std::string string(const char *key, const char *missing);
  // The object with the id that the attribute has; a missing object is a
  // problem. Null without the attribute, too.
  const Node *reference(const char *attribute);
  // The child of this name with this "key" ("" for none), or null. Two of
  // them are a problem. The "key" counts as read.
  const Node *child(const char *element, const char *key);
  // The value of the attribute has to be 'only', else it is refused.
  void expect(const char *attribute, const char *only);
  // Counts the element, its attributes and everything below as read: for what
  // is known to change nothing, whatever it says.
  void skip();
  // For an element that stands for an object: false, with a problem, without
  // an "id".
  bool requireID();

  // The value of the attribute is not one that can be compiled.
  void refuse(const char *attribute);
  // The element cannot be compiled, for this reason.
  void refuseElement(const std::string &reason);

private:
  const std::string *find(const char *attribute);

  const Node &node;
  Problems &problems;
};

} // namespace document

#endif // OSXCROSS_IBTOOL_DOCUMENT_READER_H
