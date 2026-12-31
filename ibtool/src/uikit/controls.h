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

#ifndef OSXCROSS_IBTOOL_UIKIT_CONTROLS_H
#define OSXCROSS_IBTOOL_UIKIT_CONTROLS_H

// Activity indicators, switches, progress views and sliders, and what all
// controls have.

#include "nib/builder.h"

namespace uikit {

// highlighted, selected and enabled.
void setControlStates(document::Reader &reader, resources::Object &control);

// The alignment attributes of a control.
void setAlignment(document::Reader &reader, resources::Object &control);

void fillActivityIndicator(document::Reader &reader, resources::Object &object,
                           nib::Builder &builder);
void fillSwitch(document::Reader &reader, resources::Object &object,
                nib::Builder &builder);
void fillProgressView(document::Reader &reader, resources::Object &object,
                      nib::Builder &builder);
void fillSlider(document::Reader &reader, resources::Object &object,
                nib::Builder &builder);

} // namespace uikit

#endif // OSXCROSS_IBTOOL_UIKIT_CONTROLS_H
