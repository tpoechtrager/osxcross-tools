/***********************************************************************
 *  OSXCross tools                                                     *
 *  Copyright (C) 2027 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see ibtool/COPYING.                         *
 ***********************************************************************/

#ifndef OSXCROSS_IBTOOL_UIKIT_EDITOR_VERSIONS_H
#define OSXCROSS_IBTOOL_UIKIT_EDITOR_VERSIONS_H

// What a document of iOS needs of the versions of its editor.

#include "document/head.h"
#include "document/problems.h"

namespace uikit {

// Refuses a document that Apple's ibtool would compile like an old editor
// where ibtool does not.
void checkEditorVersion(const document::Document &document,
                        const document::Head &head,
                        document::Problems &problems);

} // namespace uikit

#endif // OSXCROSS_IBTOOL_UIKIT_EDITOR_VERSIONS_H
