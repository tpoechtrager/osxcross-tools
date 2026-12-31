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

#ifndef OSXCROSS_IBTOOL_APPKIT_REUSABLE_VIEWS_H
#define OSXCROSS_IBTOOL_APPKIT_REUSABLE_VIEWS_H

// Views that a table makes copies of. Each one is an object of the NIB and
// has, with everything in it, a NIB of its own inside of that one.

#include <string>
#include <utility>
#include <vector>

#include "nib/builder.h"

namespace appkit {

struct ReusableView {
  const document::Node *view;
  const document::Node *holder; // what has it, such as a table column
  std::string identifier;       // to reuse it by
  // The frames that the view and views in it get.
  std::vector<std::pair<const document::Node *, nib::Rect>> frames;
};

// Refuses the views and connections of 'views' that Apple's ibtool does not
// write in a known way.
void checkReusableViews(const std::vector<ReusableView> &views,
                        nib::Builder &builder);

// The NIBs of the views, by their identifiers. None is compiled once there is
// a problem.
resources::Object *makeReusableViewNibs(const std::vector<ReusableView> &views,
                                        nib::Builder &builder);

void fillTableCellView(document::Reader &reader, resources::Object &object,
                       nib::Builder &builder);

} // namespace appkit

#endif // OSXCROSS_IBTOOL_APPKIT_REUSABLE_VIEWS_H
