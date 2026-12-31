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
std::vector<resources::Object *>
makeConstraints(const document::Node &holder, nib::Builder &builder,
                std::vector<const document::Node *> &named);

// The view that 'item' of a constraint is, or whose safe area it is.
const document::Node *getItemView(const document::Node &item);

// The view around 'item', null for one at the top.
const document::Node *getItemParent(const document::Node &item);

} // namespace uikit

#endif // OSXCROSS_IBTOOL_UIKIT_CONSTRAINTS_H
