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

#ifndef OSXCROSS_IBTOOL_UIKIT_STACK_VIEWS_H
#define OSXCROSS_IBTOOL_UIKIT_STACK_VIEWS_H

// UIStackView.

#include <string>

#include "nib/builder.h"

namespace uikit {

// The fill function of <stackView>.
void fillStackView(document::Reader &reader, resources::Object &object,
                   nib::Builder &builder);

// The "spacing" or "spacingType" of 'reader', an element or a variation.
// False without either; 'spacing' stays 0 then.
bool readSpacing(document::Reader &reader, double &spacing);

// The value of "axis", "alignment" or "distribution".
int64_t readStackChoice(document::Reader &reader, const std::string &name);

} // namespace uikit

#endif // OSXCROSS_IBTOOL_UIKIT_STACK_VIEWS_H
