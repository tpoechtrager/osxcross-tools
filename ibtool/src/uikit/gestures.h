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

#ifndef OSXCROSS_IBTOOL_UIKIT_GESTURES_H
#define OSXCROSS_IBTOOL_UIKIT_GESTURES_H

// Gesture recognizers.

#include <string>
#include <vector>

#include "nib/builder.h"

namespace uikit {

// The UIKit class of a recognizer element, or null for any other element.
const char *getRecognizerClass(const std::string &element);

// The objects beside a controller in the order in which Apple's ibtool lists
// them at the top of its NIB: recognizers by class, and of one class the last
// of the document first. Where other objects come was not measured.
std::vector<const document::Node *>
sortRecognizers(std::vector<const document::Node *> others);

// The fill function of <tapGestureRecognizer>.
void fillTapRecognizer(document::Reader &reader, resources::Object &object,
                       nib::Builder &builder);

// The fill function of <pongPressGestureRecognizer>, a long press.
void fillLongPressRecognizer(document::Reader &reader,
                             resources::Object &object,
                             nib::Builder &builder);

// The fill function of <panGestureRecognizer>.
void fillPanRecognizer(document::Reader &reader, resources::Object &object,
                       nib::Builder &builder);

// The fill function of <screenEdgePanGestureRecognizer>.
void fillScreenEdgeRecognizer(document::Reader &reader,
                              resources::Object &object,
                              nib::Builder &builder);

// The fill function of <swipeGestureRecognizer>.
void fillSwipeRecognizer(document::Reader &reader, resources::Object &object,
                         nib::Builder &builder);

// The fill function of pinch and rotation recognizers.
void fillPlainRecognizer(document::Reader &reader, resources::Object &object,
                         nib::Builder &builder);

} // namespace uikit

#endif // OSXCROSS_IBTOOL_UIKIT_GESTURES_H
