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

#ifndef OSXCROSS_IBTOOL_UIKIT_ARCHIVES_H
#define OSXCROSS_IBTOOL_UIKIT_ARCHIVES_H

// The NIBs of UIKit: those of XIBs and those of the controllers and views of a
// storyboard. All end in the same way.

#include <vector>

#include "nib/builder.h"
#include "uikit/storyboard.h"

namespace uikit {

// The NIB of a XIB, with the objects 'roots'.
bool makeXibNib(const nib::Pass &pass,
                const std::vector<const document::Node *> &roots,
                util::Bytes &data);

// The NIB of the view of a controller, whose proxies and outlet are not in the
// document. numberOutside() gives the objects of the proxies in 'outside'.
bool makeViewNib(const nib::Pass &pass, const Archive &archive,
                 const std::vector<const document::Node *> &outside,
                 util::Bytes &data);

// The NIB of a view controller, which loads the NIB of its view and hands it
// the outside objects of that NIB.
bool makeControllerNib(const nib::Pass &pass, const Archive &archive,
                       const std::vector<const document::Node *> &outside,
                       util::Bytes &data);

} // namespace uikit

#endif // OSXCROSS_IBTOOL_UIKIT_ARCHIVES_H
