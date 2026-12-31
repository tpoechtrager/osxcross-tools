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

#include "nib/builder.h"

namespace uikit {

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
