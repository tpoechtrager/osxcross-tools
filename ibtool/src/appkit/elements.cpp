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

#include "appkit/elements.h"

#include "nib/custom-class.h"

namespace appkit {

const nib::Element Elements[] = {
    {"application", "NSCustomObject", createApplication, fillApplication},
    {"box", "NSBox", nib::makeSwappable, fillBox},
    {"button", "NSButton", nib::makeSwappable, fillButton},
    {"buttonCell", "NSButtonCell", nib::makePlain, fillButtonCell},
    {"clipView", "NSClipView", nib::makePlain, fillClipView},
    {"customObject", "NSCustomObject", createCustomObject, nullptr},
    {"customView", "NSView", createCustomView, fillCustomView},
    {"imageCell", "NSImageCell", nib::makePlain, fillImageCell},
    {"imageView", "NSImageView", nib::makeSwappable, fillImageView},
    {"menu", "NSMenu", nib::makePlain, fillMenu},
    {"menuItem", "NSMenuItem", createMenuItem, fillMenuItem},
    {"popUpButton", "NSPopUpButton", nib::makeSwappable, fillPopUpButton},
    {"popUpButtonCell", "NSPopUpButtonCell", nib::makePlain,
     fillPopUpButtonCell},
    {"scrollView", "NSScrollView", nib::makePlain, fillScrollView},
    {"scroller", "NSScroller", nib::makePlain, fillScroller},
    {"textField", "NSTextField", nib::makeSwappable, fillTextField},
    {"textFieldCell", "NSTextFieldCell", nib::makePlain, fillTextFieldCell},
    {"textView", "NSTextView", nib::makePlain, fillTextView},
    {"userDefaultsController", "NSUserDefaultsController",
     createUserDefaultsController, nullptr},
    {"view", "NSView", nib::makeSwappable, fillView},
    {"window", "NSWindowTemplate", createWindow, fillWindow},
};

const size_t ElementCount = sizeof(Elements) / sizeof(*Elements);

} // namespace appkit
