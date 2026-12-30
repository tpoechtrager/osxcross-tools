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

#ifndef OSXCROSS_IBTOOL_DOCUMENT_DESIGN_NAMES_H
#define OSXCROSS_IBTOOL_DOCUMENT_DESIGN_NAMES_H

// What a document holds for Interface Builder only and what does not change
// the output of Apple's ibtool.

#include <string>

#include "document/document.h"

namespace document {

// 'parent' is the name of the parent of the element, "" for the root; 'ios'
// for a document of iOS.
bool isDesignAttribute(const std::string &element, const std::string &parent,
                       bool ios, const std::string &attribute);
// An element that is left out with everything in it.
bool isDesignElement(const Node &node);

} // namespace document

#endif // OSXCROSS_IBTOOL_DOCUMENT_DESIGN_NAMES_H
