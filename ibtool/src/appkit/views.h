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

#ifndef OSXCROSS_IBTOOL_APPKIT_VIEWS_H
#define OSXCROSS_IBTOOL_APPKIT_VIEWS_H

// What all views share.

#include <string>

#include "nib/builder.h"

namespace appkit {

// What the classes of views differ in.
struct ViewClass {
  uint32_t flags;          // bits of NSvFlags that the class adds
  int horizontalHugging;   // the priority that is not written
  int verticalHugging;
  bool emptySubviews;      // NSSubviews is written without subviews too
};

// The names of the lists of views of a stack view with gravity areas.
extern const char *const StackViewAreas[3];

// The views of a stack view: its subviews, or those of its areas in their
// order.
std::vector<const document::Node *> getStackedViews(const document::Node &node);

// Whether the view says that its mask is not to be translated into
// constraints. Only looks; fillViewKeys() reads and checks the attribute.
bool isTranslated(const document::Node &view);

// Whether a list of this name holds subviews.
bool isViewList(const std::string &name);

// The bit of a view that has no focus ring. Controls do not have it.
uint32_t readFocusRing(document::Reader &reader);

// The frame of the view, its flags, priorities, superview and subviews.
void fillViewKeys(document::Reader &reader, resources::Object &object,
                  const ViewClass &view, nib::Builder &builder);

// Whether Apple's tool keeps the numbers of 'rect': it cuts a width or height
// down to 10000, and a far position to another one.
bool isKeptRect(const nib::Rect &rect);

// "{400, 120}" and "{{20, 51}, {360, 22}}".
std::string formatSize(double width, double height);
std::string formatRect(const nib::Rect &rect);

} // namespace appkit

#endif // OSXCROSS_IBTOOL_APPKIT_VIEWS_H
