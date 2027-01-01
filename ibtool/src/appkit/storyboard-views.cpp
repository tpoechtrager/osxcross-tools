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

#include "appkit/storyboard.h"

#include <string>

#include "document/reader.h"

namespace appkit {

void checkViews(const document::Node &view, document::Problems &problems) {
  // Apple's ibtool writes tables and text views of a storyboard otherwise than
  // those of a XIB: header heights, colors and defaults of the substitutions.
  const std::string &name = view.getName();
  // A matrix has other flags and another selection there.
  if (name == "tableView" || name == "outlineView" || name == "textView" ||
      name == "matrix") {
    document::Reader(view, problems)
        .refuseElement("is not supported in storyboards of macOS");
    return;
  }
  for (const document::Node *child : view.getChildren())
    checkViews(*child, problems);
}

} // namespace appkit
