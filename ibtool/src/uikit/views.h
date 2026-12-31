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

#ifndef OSXCROSS_IBTOOL_UIKIT_VIEWS_H
#define OSXCROSS_IBTOOL_UIKIT_VIEWS_H

// What all views have, and UIView.

#include <initializer_list>

#include "nib/builder.h"

namespace uikit {

// The name for nib::Builder::getNamed() of UINibTraitStorageListsKey, which is
// made before the views are compiled.
extern const char *const TraitStoragesName;

// What a class of view has as its usual value.
struct Usual {
  int64_t hugging = 250;
};

// Gives 'view' its place, as the table of frames has it, and what every view
// has. False, with a problem, without a frame.
bool setViewValues(document::Reader &reader, resources::Object &view,
                   nib::Builder &builder, const Usual &usual);

resources::Object *makeList(nib::Builder &builder,
                            const std::vector<resources::Object *> &items);

// The data of a point, a size or four margins: a 7 and the doubles.
util::Bytes packDoubles(std::initializer_list<double> values);

// The constraints of a view without subviews.
void setOwnConstraints(const document::Node &node, resources::Object &view,
                       nib::Builder &builder);

// The create function of views: the class of the element, or a class swapper
// that makes the custom class in its place.
resources::Object *makeViewObject(document::Reader &reader,
                                  const nib::Element &element,
                                  nib::Builder &builder);

// The fill function of <view>.
void fillView(document::Reader &reader, resources::Object &object,
              nib::Builder &builder);

} // namespace uikit

#endif // OSXCROSS_IBTOOL_UIKIT_VIEWS_H
