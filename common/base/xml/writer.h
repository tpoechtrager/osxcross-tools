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

#ifndef OSXCROSS_COMMON_BASE_XML_WRITER_H
#define OSXCROSS_COMMON_BASE_XML_WRITER_H

// Writes a tree of elements (xml/element.h) as a document. It knows nothing
// of the formats that use it; the layout is set by WriteSettings.
//
// The layout is the one of libxml2's formatted output: an element with
// children has each child on a line of its own, indented by one 'indent' for
// each level; an element with text only is on one line; an element without
// text and children is written as <name/>.

#include <string>
#include <vector>

#include "common/base/xml/element.h"

namespace xml {

struct WriteSettings {
  WriteSettings() : indent(" "), declaration(true) {}

  // What one level of nesting adds to the start of a line.
  std::string indent;
  // Start with <?xml version="1.0" encoding="UTF-8"?> and a line feed.
  bool declaration;
  // The text of the elements with these names is written as CDATA sections.
  std::vector<std::string> cdata;
};

// Appends the document of 'root' to 'out', with a line feed after the root
// element. The text is escaped (& < > and a carriage return; also the quote,
// tab and line feed in attribute values). Fails, with a lower case reason
// and 'out' unchanged, for a name that is not a plain XML name, a character
// that XML 1.0 does not allow and an element that has both children and
// text other than white space (the tree cannot say where the text stood).
// The text of an element with children is left out if it is only white
// space. The text must be UTF-8; it is not checked beyond the control
// characters.
bool write(const Element &root, const WriteSettings &settings,
           std::string &out, std::string &error);

} // namespace xml

#endif // OSXCROSS_COMMON_BASE_XML_WRITER_H
