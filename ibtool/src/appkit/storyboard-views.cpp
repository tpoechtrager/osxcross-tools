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

#include <set>
#include <string>

#include "appkit/views.h"
#include "document/reader.h"

namespace appkit {

namespace {

// The views of a view controller that compile like those of Apple's ibtool.
// Others differ there from the views of a XIB (a <customView> is swapped).
bool isSupported(const document::Node &view) {
  static const std::set<std::string> Names = {
      "button", "imageView",        "progressIndicator",
      "slider", "segmentedControl", "view"};
  if (view.getName() == "textField")
    return isLabel(view);
  return Names.count(view.getName()) != 0;
}

// Custom classes of views and cells are swapped differently than in XIBs.
void checkClasses(const document::Node &node, document::Problems &problems) {
  if (document::findValue(node, "customClass"))
    document::Reader(node, problems).refuse("customClass");
  for (const document::Node *child : node.getChildren())
    checkClasses(*child, problems);
}

void checkView(const document::Node &view, document::Problems &problems) {
  const document::Node *list = document::findChild(view, "subviews", "");
  if (!list)
    return;
  for (const document::Node *child : list->getChildren()) {
    if (isSupported(*child))
      checkView(*child, problems);
    else
      document::Reader(*child, problems)
          .refuseElement("is not supported in storyboards of macOS");
  }
}

} // namespace

void checkViews(const document::Node &view, document::Problems &problems) {
  checkClasses(view, problems);
  checkView(view, problems);
}

} // namespace appkit
