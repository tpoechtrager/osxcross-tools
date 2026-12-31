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

#include "uikit/elements.h"

#include "uikit/controllers.h"
#include "uikit/guides.h"
#include "uikit/image-views.h"
#include "uikit/views.h"

namespace uikit {

const nib::Element Elements[] = {
    {"view", "UIView", nib::makePlain, fillView, nib::Anywhere, nullptr,
     nullptr},
    {"imageView", "UIImageView", nib::makePlain, fillImageView,
     nib::Anywhere, nullptr, nullptr},
    {"viewLayoutGuide", "UILayoutGuide", nib::makePlain, fillSafeAreaGuide,
     nib::Anywhere, nullptr, nullptr},
    {"constraint", "NSLayoutConstraint", nib::makePlain, nullptr,
     nib::Anywhere, nullptr, nullptr},
    {"viewController", "UIViewController", makeController, fillController,
     nib::Anywhere, nullptr, nullptr},
};

const size_t ElementCount = sizeof(Elements) / sizeof(Elements[0]);

} // namespace uikit
