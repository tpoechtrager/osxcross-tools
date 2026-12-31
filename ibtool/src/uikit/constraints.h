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

#ifndef OSXCROSS_IBTOOL_UIKIT_CONSTRAINTS_H
#define OSXCROSS_IBTOOL_UIKIT_CONSTRAINTS_H

#include <vector>

#include "nib/builder.h"

namespace uikit {

// The <constraints> of 'holder' as objects, in the order of the archive.
// Their items have to have their notes already. 'named' gets the nodes of the
// items.
// The <constraints> are those of 'listOwner', if it is not 'holder'.
std::vector<resources::Object *>
makeConstraints(const document::Node &holder, nib::Builder &builder,
                std::vector<const document::Node *> &named,
                const document::Node *listOwner = nullptr);

// Tells 'builder' the views that a constraint of 'node' and below is about. A
// view is filled before the constraints of the views around it are read.
void findConstrained(const document::Node &node, nib::Builder &builder);

} // namespace uikit

#endif // OSXCROSS_IBTOOL_UIKIT_CONSTRAINTS_H
