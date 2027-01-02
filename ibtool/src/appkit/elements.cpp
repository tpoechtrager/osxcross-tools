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

#include "appkit/formatters.h"
#include "appkit/reusable-views.h"

#include "nib/custom-class.h"

namespace appkit {

namespace {

const unsigned Subview = nib::AsSubview | nib::IsView;
const unsigned Constrained = nib::OwnsConstraints;
const unsigned Container = Subview | nib::AsObject;
const unsigned Control = Subview | nib::SendsActions | nib::HasToolTip;

} // unnamed namespace

const nib::Element Elements[] = {
    {"application", "NSCustomObject", createApplication, fillApplication,
     nib::AsObject, nullptr, nullptr},
    {"box", "NSBox", nib::makeSwappable, fillBox, Subview | Constrained,
     nullptr, nullptr},
    {"button", "NSButton", nib::makeSwappable, fillButton,
     Control | Constrained, nullptr, nullptr},
    {"buttonCell", "NSButtonCell", nib::makeSwappable, fillButtonCell,
     nib::SendsActions,
     "button/cell matrix/prototype column/ tableColumn/dataCell", nullptr},
    {"clipView", "NSClipView", nib::makeSwappable, fillClipView, nib::IsView,
     "scrollView/contentView", "subviews"},
    // appkit/constraints.cpp compiles those of a view.
    {"constraint", "NSLayoutConstraint", nib::makePlain, nullptr, 0,
     "constraints/", nullptr},
    {"customObject", "NSCustomObject", createCustomObject, nullptr,
     nib::AsObject, nullptr, nullptr},
    {"customView", "NSView", createCustomView, fillCustomView,
     Container | nib::HasToolTip | Constrained, nullptr, "subviews"},
    {"imageCell", "NSImageCell", nib::makePlain, fillImageCell, 0,
     "imageView/cell tableColumn/dataCell", nullptr},
    {"imageView", "NSImageView", nib::makeSwappable, fillImageView,
     Subview | nib::HasAccessControl | nib::HasToolTip | Constrained, nullptr,
     nullptr},
    {"matrix", "NSMatrix", nib::makeSwappable, fillMatrix,
     Control | Constrained, nullptr, nullptr},
    {"menu", "NSMenu", nib::makePlain, fillMenu,
     nib::AsObject | nib::HasAccessControl,
     "menuItem/submenu popUpButtonCell/menu application/mainMenu", nullptr},
    {"menuItem", "NSMenuItem", nib::makePlain, fillMenuItem,
     nib::SendsActions | nib::HasToolTip, "menu/items", nullptr},
    {"outlineView", "NSOutlineView", nib::makeSwappable, fillTableView,
     nib::IsView | nib::SendsActions | nib::HasToolTip, "clipView/subviews",
     nullptr},
    {"popUpButton", "NSPopUpButton", nib::makeSwappable, fillPopUpButton,
     Control | Constrained, nullptr, nullptr},
    {"popUpButtonCell", "NSPopUpButtonCell", nib::makeSwappable,
     fillPopUpButtonCell, 0, "popUpButton/cell", nullptr},
    {"progressIndicator", "NSProgressIndicator", nib::makeSwappable,
     fillProgressIndicator, Subview | Constrained, nullptr, nullptr},
    {"scrollView", "NSScrollView", nib::makeSwappable, fillScrollView,
     Subview | Constrained | nib::OwnSubviews, nullptr, nullptr},
    {"scroller", "NSScroller", nib::makeSwappable, fillScroller,
     nib::IsView | nib::MayBeEmpty,
     "scrollView/horizontalScroller scrollView/verticalScroller", nullptr},
    {"secureTextField", "NSSecureTextField", nib::makeSwappable,
     fillSecureTextField, Control | Constrained, nullptr, nullptr},
    {"secureTextFieldCell", "NSSecureTextFieldCell", nib::makeSwappable,
     fillSecureTextFieldCell, 0, "secureTextField/cell", nullptr},
    {"comboBox", "NSComboBox", nib::makeSwappable, fillComboBox,
     Control | Constrained, nullptr, nullptr},
    {"comboBoxCell", "NSComboBoxCell", nib::makeSwappable, fillComboBoxCell, 0,
     "comboBox/cell tableColumn/dataCell", nullptr},
    {"searchField", "NSSearchField", nib::makeSwappable, fillSearchField,
     Control | Constrained, nullptr, nullptr},
    {"searchFieldCell", "NSSearchFieldCell", nib::makeSwappable,
     fillSearchFieldCell, 0, "searchField/cell", nullptr},
    {"segmentedControl", "NSSegmentedControl", nib::makeSwappable,
     fillSegmentedControl, Control | Constrained, nullptr, nullptr},
    {"segmentedCell", "NSSegmentedCell", nib::makeSwappable, fillSegmentedCell,
     0, "segmentedControl/cell", nullptr},
    {"tokenField", "NSTokenField", nib::makeSwappable, fillTokenField,
     Control | Constrained, nullptr, nullptr},
    {"tokenFieldCell", "NSTokenFieldCell", nib::makeSwappable,
     fillTokenFieldCell, 0, "tokenField/cell", nullptr},
    {"slider", "NSSlider", nib::makeSwappable, fillSlider,
     Control | Constrained, nullptr, nullptr},
    {"sliderCell", "NSSliderCell", nib::makeSwappable, fillSliderCell, 0,
     "slider/cell", nullptr},
    {"splitView", "NSSplitView", nib::makeSwappable, fillSplitView,
     Subview | Constrained, nullptr, "subviews"},
    {"stackView", "NSStackView", nib::makeSwappable, fillStackView,
     Subview | nib::HasAccessControl | Constrained | nib::MayBeEmpty, nullptr,
     "subviews beginningViews middleViews endViews"},
    {"stepper", "NSStepper", nib::makeSwappable, fillStepper,
     Control | Constrained, nullptr, nullptr},
    {"stepperCell", "NSStepperCell", nib::makeSwappable, fillStepperCell, 0,
     "stepper/cell", nullptr},
    {"tabView", "NSTabView", nib::makeSwappable, fillTabView,
     Subview | Constrained | nib::OwnSubviews, nullptr, nullptr},
    {"tabViewItem", "NSTabViewItem", nib::makePlain, fillTabViewItem, 0,
     "tabView/tabViewItems", nullptr},
    {"textField", "NSTextField", nib::makeSwappable, fillTextField,
     Control | Constrained, nullptr, nullptr},
    {"textFieldCell", "NSTextFieldCell", nib::makeSwappable, fillTextFieldCell,
     nib::SendsActions, "textField/cell tableColumn/dataCell", nullptr},
    {"numberFormatter", "NSNumberFormatter", nib::makePlain,
     fillNumberFormatter, 0, "textFieldCell/formatter", nullptr},
    {"tableColumn", "NSTableColumn", nib::makePlain, fillTableColumn, 0,
     "tableView/tableColumns outlineView/tableColumns", nullptr},
    {"tableHeaderView", "NSTableHeaderView", nib::makeSwappable,
     fillTableHeaderView, nib::IsView, "scrollView/headerView", nullptr},
    {"tableCellView", "NSTableCellView", nib::makeSwappable, fillTableCellView,
     Container | Constrained | nib::MayBeEmpty,
     "tableColumn/prototypeCellViews", "subviews"},
    {"tableView", "NSTableView", nib::makeSwappable, fillTableView,
     nib::IsView | nib::SendsActions | nib::HasToolTip, "clipView/subviews",
     nullptr},
    {"textView", "NSTextView", nib::makeSwappable, fillTextView, nib::IsView,
     "clipView/subviews", nullptr},
    {"userDefaultsController", "NSUserDefaultsController",
     createUserDefaultsController, nullptr, nib::AsObject, nullptr, nullptr},
    {"view", "NSView", nib::makeSwappable, fillView, Container | Constrained,
     "window/contentView box/contentView tabViewItem/view "
     "viewController/view",
     "subviews"},
    {"visualEffectView", "NSVisualEffectView", nib::makeSwappable,
     fillVisualEffectView, Subview | Constrained, nullptr, "subviews"},
    {"window", "NSWindowTemplate", createWindow, fillWindow,
     nib::AsObject | nib::HasAccessControl, "windowController/window",
     nullptr},
};

const size_t ElementCount = sizeof(Elements) / sizeof(*Elements);

} // namespace appkit
