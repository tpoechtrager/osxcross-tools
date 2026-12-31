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

namespace {

const unsigned Subview = nib::AsSubview | nib::IsView;
const unsigned Container =
    Subview | nib::AsObject | nib::HasSubviews;

} // unnamed namespace

const nib::Element Elements[] = {
    {"application", "NSCustomObject", createApplication, fillApplication,
     nib::AsObject, nullptr},
    {"box", "NSBox", nib::makeSwappable, fillBox, Subview, nullptr},
    {"button", "NSButton", nib::makeSwappable, fillButton,
     Subview | nib::SendsActions, nullptr},
    {"buttonCell", "NSButtonCell", nib::makePlain, fillButtonCell,
     nib::SendsActions, "button/cell"},
    {"clipView", "NSClipView", nib::makePlain, fillClipView,
     nib::IsView | nib::HasSubviews, "scrollView/contentView"},
    // appkit/constraints.cpp compiles those of a view.
    {"constraint", "NSLayoutConstraint", nib::makePlain, nullptr, 0,
     "constraints/"},
    {"customObject", "NSCustomObject", createCustomObject, nullptr,
     nib::AsObject, nullptr},
    {"customView", "NSView", createCustomView, fillCustomView, Container,
     nullptr},
    {"imageCell", "NSImageCell", nib::makePlain, fillImageCell, 0,
     "imageView/cell"},
    {"imageView", "NSImageView", nib::makeSwappable, fillImageView,
     Subview | nib::HasAccessControl, nullptr},
    {"menu", "NSMenu", nib::makePlain, fillMenu,
     nib::AsObject | nib::HasAccessControl,
     "menuItem/submenu popUpButtonCell/menu application/mainMenu"},
    {"menuItem", "NSMenuItem", nib::makePlain, fillMenuItem, nib::SendsActions,
     "menu/items"},
    {"popUpButton", "NSPopUpButton", nib::makeSwappable, fillPopUpButton,
     Subview | nib::SendsActions, nullptr},
    {"popUpButtonCell", "NSPopUpButtonCell", nib::makePlain,
     fillPopUpButtonCell, 0, "popUpButton/cell"},
    {"progressIndicator", "NSProgressIndicator", nib::makeSwappable,
     fillProgressIndicator, Subview, nullptr},
    {"scrollView", "NSScrollView", nib::makePlain, fillScrollView, Subview,
     nullptr},
    {"scroller", "NSScroller", nib::makePlain, fillScroller, nib::IsView,
     "scrollView/horizontalScroller scrollView/verticalScroller"},
    {"stackView", "NSStackView", nib::makeSwappable, fillStackView,
     Subview | nib::HasSubviews | nib::HasAccessControl, nullptr},
    {"textField", "NSTextField", nib::makeSwappable, fillTextField,
     Subview | nib::SendsActions, nullptr},
    {"textFieldCell", "NSTextFieldCell", nib::makePlain, fillTextFieldCell,
     nib::SendsActions, "textField/cell"},
    {"textView", "NSTextView", nib::makePlain, fillTextView, nib::IsView,
     "clipView/subviews"},
    {"userDefaultsController", "NSUserDefaultsController",
     createUserDefaultsController, nullptr, nib::AsObject, nullptr},
    {"view", "NSView", nib::makeSwappable, fillView, Container,
     "window/contentView box/contentView"},
    {"visualEffectView", "NSVisualEffectView", nib::makeSwappable,
     fillVisualEffectView, Subview | nib::HasSubviews, nullptr},
    {"window", "NSWindowTemplate", createWindow, fillWindow,
     nib::AsObject | nib::HasAccessControl, nullptr},
};

const size_t ElementCount = sizeof(Elements) / sizeof(*Elements);

} // namespace appkit
