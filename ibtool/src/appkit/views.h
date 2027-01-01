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

// What a table scroll view says to its scrollers: whether they are hidden,
// whatever the document says.
struct ScrollerNote : nib::Note {
  explicit ScrollerNote(bool hidden) : hidden(hidden) {}
  bool hidden;
};

// The names of the lists of views of a stack view with gravity areas.
extern const char *const StackViewAreas[3];

// The view hierarchy of the archive, which the elements of the document do
// not show directly: a box has its content view as a subview, and the areas
// of a stack view are lists of its subviews too.

// The elements whose views belong to the view of 'node' in the document:
// those of its lists, the parts of a box or scroll view and the views of all
// items of a tab view, in the order of the document.
std::vector<const document::Node *> getViewsBelow(const document::Node &node);

// Those of them that are subviews of it in the archive: a tab view has the
// view of the selected item only.
std::vector<const document::Node *> getSubviews(const document::Node &node);

// The element whose view is the superview of the view of 'node', null for one
// without, such as the content view of a window.
const document::Node *getViewAbove(const document::Node &node);

// Whether the elements of 'list' are subviews of the element around it.
bool isViewList(const document::Node &list);

// Whether the view says that its mask is not to be translated into
// constraints. Only looks; fillViewKeys() reads and checks the attribute.
bool isTranslated(const document::Node &view);

// The bits of an autoresizing mask in NSvFlags.
const uint32_t FlexibleMinX = 1;
const uint32_t WidthSizable = 2;
const uint32_t FlexibleMaxX = 4;
const uint32_t FlexibleMinY = 8;
const uint32_t HeightSizable = 16;
const uint32_t FlexibleMaxY = 32;

// The bits of the element's <autoresizingMask>; 'given' says whether it has
// one.
uint32_t readAutoresizingMask(document::Reader &reader, nib::Builder &builder,
                              bool &given);

// The bit of a view that has no focus ring. Controls do not have it.
uint32_t readFocusRing(document::Reader &reader);

// The frame of the view, its flags, priorities, superview and subviews.
void fillViewKeys(document::Reader &reader, resources::Object &object,
                  const ViewClass &view, nib::Builder &builder);

// The width and height of 'size', a <size> or <value type="size">; 0 for a
// missing one. False unless it has both.
bool readDimensions(document::Reader &size, double &width, double &height);

// Whether Apple's tool keeps the numbers of 'rect': it cuts a width or height
// down to 10000, and a far position to another one.
bool isKeptRect(const nib::Rect &rect);

// "{400, 120}" and "{{20, 51}, {360, 22}}".
std::string formatSize(double width, double height);
std::string formatRect(const nib::Rect &rect);

// The name by which the builder of a NIB knows the view of a window that the
// document has none for.
const char *const ContentViewName = "contentView";

// Whether a <textField> is a label: neither editable nor with a border.
bool isLabel(const document::Node &field);

} // namespace appkit

#endif // OSXCROSS_IBTOOL_APPKIT_VIEWS_H
