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

#ifndef OSXCROSS_IBTOOL_DOCUMENT_RESOURCES_H
#define OSXCROSS_IBTOOL_DOCUMENT_RESOURCES_H

// The <resources> of a document.

#include <string>

#include "document/document.h"
#include "document/problems.h"

namespace document {

// The resource of this element name and name, or null. It and its "name" count
// as read; the resources of other names count only when somebody looks them
// up. Two of one name are a problem.
const Node *findResource(const Document &document, const char *element,
                         const std::string &name, Problems &problems);

} // namespace document

#endif // OSXCROSS_IBTOOL_DOCUMENT_RESOURCES_H
