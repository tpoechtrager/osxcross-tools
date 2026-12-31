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

// The attributes of windows, controls and their cells.

#include "changes.h"

const std::vector<Attribute> ControlAttributes = {
    {"document", "customObjectInstantitationMethod", "x", Removed},
    {"window", "title", nullptr, "Other"},
    {"window", "allowsToolTipsWhenApplicationIsInactive", "x", Removed},
    {"window", "autorecalculatesKeyViewLoop", "x", Removed},
    {"window", "releasedWhenClosed", "x", Removed},
    {"window", "animationBehavior", "x", NoOther}, // no effect
    {"windowStyleMask", "key", "x", NoOther},
    {"windowStyleMask", "titled", "NO", Removed},
    {"windowStyleMask", "closable", "NO", Removed},
    {"windowStyleMask", "miniaturizable", "NO", Removed},
    {"windowStyleMask", "resizable", "NO", Removed},
    {"windowStyleMask", "utility", "x", Removed},
    {"windowStyleMask", "documentModal", "x", Removed},
    {"window", "customClass", "", "MyPanel"},
    {"value", "key", "x", NoOther},
    {"value", "type", "x", NoOther},
    {"value", "width", "a", "700"},
    {"value", "height", "a", "700"},
    {"windowPositionMask", "key", "x", NoOther},
    {"windowPositionMask", "leftStrut", "NO", Removed},
    {"windowPositionMask", "rightStrut", "NO", Removed},
    {"windowPositionMask", "topStrut", "NO", Removed},
    {"windowPositionMask", "bottomStrut", "NO", Removed},
    {"autoresizingMask", "flexibleMinX", "NO", Removed},
    {"autoresizingMask", "flexibleMaxX", "NO", Removed},
    {"autoresizingMask", "flexibleMinY", "NO", Removed},
    {"autoresizingMask", "flexibleMaxY", "NO", Removed},
    {"button", "verticalHuggingPriority", "0", "700"},
    {"textField", "textCompletion", "x", Removed},
    // Without it there is no metaFont, which is refused.
    {"font", "usesAppearanceFont", "x", NoOther},
    {"textField", "verticalHuggingPriority", "0", "700"},
    {"buttonCell", "key", "x", NoOther},
    {"buttonCell", "type", "x", NoOther},
    {"buttonCell", "title", nullptr, "Other"},
    {"buttonCell", "bezelStyle", "x", "regularSquare"},
    {"buttonCell", "alignment", "x", "left"},
    {"buttonCell", "borderStyle", "x", Removed},
    {"buttonCell", "imageScaling", "x", "proportionallyUpOrDown"},
    {"buttonCell", "inset", "7", "0"},
    {"behavior", "key", "x", NoOther},
    {"behavior", "pushIn", "NO", NoOther},
    {"behavior", "lightByBackground", "NO", NoOther},
    {"behavior", "lightByGray", "NO", NoOther},
    {"font", "key", "x", NoOther},
    {"font", "metaFont", "x", "smallSystem"},
    {"textFieldCell", "key", "x", NoOther},
    {"textFieldCell", "scrollable", "x", Removed},
    {"textFieldCell", "lineBreakMode", "x", "charWrapping"},
    {"textFieldCell", "selectable", "x", NoOther}, // set by "editable" too
    {"textFieldCell", "editable", "x", Removed},
    {"textFieldCell", "sendsActionOnEndEditing", "x", Removed},
    {"textFieldCell", "borderStyle", "x", "border"},
    {"textFieldCell", "drawsBackground", "x", Removed},
    {"color", "catalog", "x", NoOther},
    {"imageView", "horizontalHuggingPriority", "0", "700"},
    {"imageView", "verticalHuggingPriority", "0", "700"},
    {"imageView", "propertyAccessControl", "x", NoOther}, // no effect
    {"imageCell", "key", "x", NoOther},
    {"image", "width", "x", NoOther}, // no effect for one of the system
    {"image", "height", "x", NoOther},
    {"imageCell", "image", "x", NoOther},
    {"imageCell", "alignment", "x", "right"},
    {"imageCell", "refusesFirstResponder", "x", Removed},
    {"imageCell", "animates", "x", Removed},
    {"imageCell", "imageScaling", "x", "axesIndependently"},
    {"imageCell", "imageFrameStyle", "x", Removed},
    {"imageCell", "imageAlignment", "x", Removed},
    {"imageCell", "editable", "x", Removed},
    {"popUpButton", "verticalHuggingPriority", "0", "700"},
    {"popUpButtonCell", "key", "x", NoOther},
    {"popUpButtonCell", "type", "x", NoOther},
    {"popUpButtonCell", "title", nullptr, NoOther}, // no effect
    {"popUpButtonCell", "bezelStyle", "x", NoOther},
    {"popUpButtonCell", "alignment", "x", "center"},
    {"popUpButtonCell", "lineBreakMode", "x", "charWrapping"},
    {"popUpButtonCell", "state", "x", NoOther}, // see menuItem
    {"popUpButtonCell", "borderStyle", "x", "border"},
    {"popUpButtonCell", "imageScaling", "x", NoOther},
    {"popUpButtonCell", "inset", "7", "0"},
    {"popUpButtonCell", "preferredEdge", "x", Removed},
    {"popUpButtonCell", "arrowPosition", "x", Removed},
    {"popUpButtonCell", "selectedItem", "x", NoOther},
    {"box", "verticalHuggingPriority", "0", "700"},
    {"box", "boxType", "x", NoOther},
    {"window", "visibleAtLaunch", "x", "YES"},
    {"customView", "customClass", nullptr, "Other"},
    {"customView", "misplaced", "x", NoOther}, // no effect
    {"behavior", "changeContents", "NO", NoOther},
    {"behavior", "doesNotDimImage", "NO", NoOther},
    {"behavior", "lightByContents", "NO", NoOther},
    {"buttonCell", "image", "x", NoOther},
    {"buttonCell", "imagePosition", "x", NoOther},
    {"buttonCell", "state", "x", Removed},
    {"menuItem", "state", "x", NoOther}, // only the selected one
    {"popUpButtonCell", "controlSize", "x", "mini"},
    {"popUpButtonCell", "enabled", "x", Removed},
    {"font", "size", "x", "13"},
    {"textFieldCell", "alignment", "x", "center"},
    {"textFieldCell", "title", nullptr, "Other"},
    {"textFieldCell", "controlSize", "x", "mini"},
    {"button", "fixedFrame", "x", NoOther}, // no effect
    {"clipView", "drawsBackground", "x", Removed},
    {"clipView", "key", "x", NoOther},
    {"scroller", "key", "x", NoOther},
    {"scroller", "doubleValue", "2", "0.25"},
    {"scroller", "hidden", "x", Removed},
    {"scroller", "horizontal", "x", NoOther},
    {"scroller", "wantsLayer", "x", NoOther}, // no effect
    {"scroller", "verticalHuggingPriority", "700", NoOther},
    {"scrollView", "fixedFrame", "x", NoOther}, // no effect
    {"scrollView", "translatesAutoresizingMaskIntoConstraints", "x", NoOther},
    {"scrollView", "hasHorizontalScroller", "x", Removed},
    {"scrollView", "hasVerticalScroller", "x", Removed},
    {"scrollView", "usesPredominantAxisScrolling", "x", Removed},
    {"scrollView", "horizontalLineScroll", "20", NoOther},
    {"scrollView", "horizontalPageScroll", "20", NoOther},
    {"scrollView", "verticalLineScroll", "20", NoOther},
    {"scrollView", "verticalPageScroll", "20", NoOther},
    {"textView", "allowsNonContiguousLayout", "x", Removed},
    {"textView", "editable", "x", Removed},
    {"textView", "findStyle", "x", Removed},
    {"textView", "importsGraphics", "x", Removed},
    {"textView", "verticallyResizable", "NO", NoOther},
    {"string", "base64-UTF8", "x", NoOther},
    // The minimum size of a text view has no effect; see changes.cpp for the
    // maximum size.
    {"size", "key", "x", NoOther},
    {"size", "width", nullptr, NoOther},
    {"size", "height", nullptr, NoOther},
    {"button", "identifier", nullptr, "other"},
    {"button", "toolTip", "", "Other"},
    {"button", "imageHugsTitle", "x", Removed},
    {"buttonCell", "alternateImage", "x", NoOther},
    {"buttonCell", "alternateTitle", nullptr, "Other"},
    {"buttonCell", "keyEquivalent", nullptr, "z"},
    {"buttonCell", "catalog", "x", NoOther},
    {"buttonCell", "controlSize", "x", "mini"},
    {"buttonCell", "allowsMixedState", "x", Removed},
    {"buttonCell", "truncatesLastVisibleLine", "x", Removed},
    {"buttonCell", "showsBorderOnlyWhileMouseInside", "x", NoOther},
    {"image", "catalog", "x", NoOther},
    {"popUpButtonCell", "pullsDown", "x", Removed},
    {"popUpButtonCell", "autoenablesItems", "x", NoOther}, // no effect
    {"popUpButtonCell", "alternateTitle", nullptr, "More"},
    {"document", "toolsVersion", "garbage", NoOther},
};
