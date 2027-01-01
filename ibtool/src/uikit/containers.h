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

#ifndef OSXCROSS_IBTOOL_UIKIT_CONTAINERS_H
#define OSXCROSS_IBTOOL_UIKIT_CONTAINERS_H

// Navigation and tab bar controllers. Their children are by relationship
// segues and inside their NIB, with their bar and the item that it has for
// each child.

#include "nib/builder.h"
#include "uikit/storyboard.h"

namespace uikit {

// Whether the element is one of these two controllers.
bool isContainer(const document::Node &controller);

// The names by which the builder of a NIB knows the bar of such a controller
// and the title of a controller.
std::string getBarName(const document::Node &controller);
std::string getTitleName(const document::Node &controller);

// Refuses the relationship segues whose output was not measured.
void checkRelationships(const Storyboard &storyboard,
                        document::Problems &problems);

// The fill function of <navigationBar> and <tabBar>. Apple's ibtool takes only
// the place of the frame of the document.
void fillBar(document::Reader &reader, resources::Object &object,
             nib::Builder &builder);

// The fill function of <navigationController> and <tabBarController>.
void fillContainer(document::Reader &reader, resources::Object &object,
                   nib::Builder &builder);

// Gives the controllers of the NIB, which are all compiled, their children.
void addChildren(const Archive &archive, nib::Builder &builder);

} // namespace uikit

#endif // OSXCROSS_IBTOOL_UIKIT_CONTAINERS_H
