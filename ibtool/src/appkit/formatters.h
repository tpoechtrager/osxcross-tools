/***********************************************************************
 *  OSXCross tools                                                     *
 *  Copyright (C) 2027 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see ibtool/COPYING.                         *
 ***********************************************************************/

#ifndef OSXCROSS_IBTOOL_APPKIT_FORMATTERS_H
#define OSXCROSS_IBTOOL_APPKIT_FORMATTERS_H

// NSNumberFormatter, as far as it was measured. Date formatters are not
// compiled: Apple's ibtool writes the date pattern of the Mac's region into
// them.

#include <cstdint>
#include <string>

#include "nib/builder.h"

namespace appkit {

void fillNumberFormatter(document::Reader &reader, resources::Object &object,
                         nib::Builder &builder);

// What the formatter of a cell makes of its title. Without one of the two flags
// the cell has no contents.
struct FormattedTitle {
  bool number; // the contents are this number
  bool text;   // the formatter does not take it, so they stay the text
  int64_t value;
};

// A title that was not measured is refused. To be called before the formatter
// is compiled, whose separators depend on whether there is a title.
FormattedTitle readFormattedTitle(document::Reader &cell,
                                  const document::Node &formatter,
                                  const std::string &title,
                                  nib::Builder &builder);

} // namespace appkit

#endif // OSXCROSS_IBTOOL_APPKIT_FORMATTERS_H
