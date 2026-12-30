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

#ifndef OSXCROSS_IBTOOL_NIB_LOCALIZED_TEXT_H
#define OSXCROSS_IBTOOL_NIB_LOCALIZED_TEXT_H

// A text of the document that can be translated.

#include <string>

#include "nib/builder.h"

namespace nib {

// An NSString, or in a document of Base.lproj an NSLocalizableString with the
// key "<id>.<attribute>" for a text that is not empty.
resources::Object *makeLocalizedText(Builder &builder,
                                     const document::Node &node,
                                     const std::string &attribute,
                                     const std::string &text);

} // namespace nib

#endif // OSXCROSS_IBTOOL_NIB_LOCALIZED_TEXT_H
