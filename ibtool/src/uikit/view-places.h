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

#ifndef OSXCROSS_IBTOOL_UIKIT_VIEW_PLACES_H
#define OSXCROSS_IBTOOL_UIKIT_VIEW_PLACES_H

// The orders of the views of a NIB of a storyboard that numbers follow.

#include <cstdint>
#include <map>
#include <vector>

#include "document/document.h"
#include "document/problems.h"
#include "uikit/storyboard.h"

namespace uikit {

// Apple's ibtool has equal connections of the views of a storyboard in this
// order: the root view, then the subviews of one view after the other, each
// time of the view that was met last. It numbers segue templates in the order
// of the levels of the views, 'byLevel'. In the NIB of a prototype it takes the
// subviews of each view from the last to the first, 'prototype', and so in a
// view with static cells.
std::map<const document::Node *, int64_t>
placeViews(const document::Node &view, bool byLevel, bool prototype);

// The <segue>s with templates that the NIB of a view has proxies for, in the
// order of their numbers, which follow those of all other objects: those of
// the views by their levels, then those of one prototype after the other.
std::vector<const document::Node *>
orderTemplates(const Archive &archive, document::Problems &problems);

} // namespace uikit

#endif // OSXCROSS_IBTOOL_UIKIT_VIEW_PLACES_H
