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
// 'subviews' are those of 'holder'; 'guide' its safe area, or null. The
// names of the constraints are only checked, and 'named' gets the nodes of
// the items.
std::vector<resources::Object *>
makeConstraints(const document::Node &holder,
                const std::vector<const document::Node *> &subviews,
                const document::Node *guide, nib::Builder &builder,
                std::vector<const document::Node *> &named);

} // namespace uikit

#endif // OSXCROSS_IBTOOL_UIKIT_CONSTRAINTS_H
