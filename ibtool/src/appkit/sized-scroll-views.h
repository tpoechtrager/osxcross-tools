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

#ifndef OSXCROSS_IBTOOL_APPKIT_SIZED_SCROLL_VIEWS_H
#define OSXCROSS_IBTOOL_APPKIT_SIZED_SCROLL_VIEWS_H

// The scroll views whose size the views beside them give.

#include <map>

#include "nib/builder.h"
#include "shared/constraints.h"

namespace appkit {

// How the constraints tie a view to the views beside it, by axis.
struct Ties {
  const document::Node *view;
  bool position[2][3]; // of the start, the end and the center
  bool size[2];        // to the size of one of them
  bool fixed[2];       // a size of its own that has to hold
};

typedef std::map<size_t, Ties> AllTies;

// Notes what a constraint ties. 'guides' are the guides in place of the items,
// or null.
void addTies(const document::Node *const (&items)[2],
             const document::Node *const (&guides)[2],
             const shared::Constraint &constraint, bool placeholder,
             AllTies &ties);

// Below macOS 15.0, Apple's ibtool computes the size of a scroll view that the
// views beside it give and gives the table and the scrollers theirs by it.
// Refuses such a view with a table.
void refuseSizedScrollViews(const AllTies &ties, nib::Builder &builder);

} // namespace appkit

#endif // OSXCROSS_IBTOOL_APPKIT_SIZED_SCROLL_VIEWS_H
