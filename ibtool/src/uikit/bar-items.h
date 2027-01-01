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

#ifndef OSXCROSS_IBTOOL_UIKIT_BAR_ITEMS_H
#define OSXCROSS_IBTOOL_UIKIT_BAR_ITEMS_H

// The items of the bars: <navigationItem>, <barButtonItem> and <tabBarItem>,
// and the <toolbarItems> of a controller.

#include <cstdint>
#include <map>
#include <vector>

#include "nib/builder.h"

namespace uikit {

// The children of a controller whose items can have views: the title view and
// the custom views are in the NIB of the controller.
std::vector<const document::Node *>
getViewItems(const document::Node &controller);

// The fill functions of the three elements.
void fillNavigationItem(document::Reader &reader, resources::Object &object,
                        nib::Builder &builder);
void fillBarButtonItem(document::Reader &reader, resources::Object &object,
                       nib::Builder &builder);
void fillTabBarItem(document::Reader &reader, resources::Object &object,
                    nib::Builder &builder);

// The UIAttributedTitle of a navigation item. Those of a NIB share their empty
// attributes.
resources::Object *makeAttributedTitle(resources::Object &title,
                                       nib::Builder &builder);

// Compiles the items that a controller has.
void readItems(document::Reader &controller, resources::Object &object,
               nib::Builder &builder);

// UINibObjectsKey lists the navigation item and the tab bar item of a
// controller and then the toolbar of a navigation controller before its segue
// templates, and the toolbar items after them.
void listItems(const document::Node &controller, nib::Builder &builder);
void listToolbarItems(const document::Node &controller, nib::Builder &builder);

// Apple's ibtool has equal connections of the bar button items of one
// controller in the reverse of this order: the back, the left and the right
// buttons of the navigation item, then the toolbar items. Those of the
// controller 'member' of the NIB come before those of the next.
void placeItems(const document::Node &controller, size_t member,
                std::map<const document::Node *, int64_t> &places);

// Apple's ibtool has the templates of a controller in this order: those of its
// own <connections>, of the views, of the toolbar items and of the back, left
// and right buttons of the navigation item. This is the place of 'node'.
int getTemplateRank(const document::Node &node,
                    const document::Node &controller);

} // namespace uikit

#endif // OSXCROSS_IBTOOL_UIKIT_BAR_ITEMS_H
