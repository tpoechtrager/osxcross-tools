/***********************************************************************
 *  OSXCross xc-project-build                                          *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see xc-project-build/COPYING.               *
 ***********************************************************************/

#ifndef OSXCROSS_XC_PROJECT_BUILD_PROJECT_XML_H
#define OSXCROSS_XC_PROJECT_BUILD_PROJECT_XML_H

// Reads the plain XML files of Xcode (contents.xcworkspacedata, .xcscheme)
// with the XML reader of common (common/base/xml/element.h).

#include <string>

#include "common/base/xml/element.h"

namespace project {

// Reads a document with one root element in UTF-8. The reader accepts what
// Xcode writes: elements nested up to 256 levels, no limit of their number, a
// DOCTYPE anywhere, but no internal subset. On an error, returns false and
// sets error to a message with the line number, such as "line 3: </a> closes
// <b>".
bool readXml(const std::string &text, xml::Element &root, std::string &error);

} // namespace project

#endif // OSXCROSS_XC_PROJECT_BUILD_PROJECT_XML_H
