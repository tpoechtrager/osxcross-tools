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

// Views, colors and images.

#include "changes.h"

// The attributes of XIBs of iOS, where they differ from those of storyboards
// and of macOS.
const std::vector<Attribute> IosXibAttributes = {
    // The editor's device and the classes of what stands for the File's Owner
    // and the First Responder change nothing.
    {"device", "id", nullptr, NoOther},
    {"device", "orientation", nullptr, NoOther},
    {"device", "appearance", nullptr, NoOther},
    {"placeholder", "placeholderIdentifier", "x", NoOther},
    {"placeholder", "customClass", nullptr, NoOther},
    {"placeholder", "customModule", nullptr, NoOther},
    {"view", "customClass", "", "OtherView"},
    {"view", "customModule", nullptr, "Other"},
    {"view", "customModuleProvider", "x", NoOther},
    {"view", "hidden", "x", Removed},
    {"view", "opaque", "x", Removed},
    {"view", "clipsSubviews", "x", Removed},
    {"view", "userInteractionEnabled", "x", Removed},
    {"view", "multipleTouchEnabled", "x", Removed},
    {"view", "autoresizesSubviews", "x", Removed},
    {"view", "clearsContextBeforeDrawing", "x", Removed},
    {"view", "contentMode", "x", "center"},
    {"view", "tag", "x", Removed},
    {"view", "alpha", "2", Removed},
    {"view", "semanticContentAttribute", "x", Removed},
    {"view", "horizontalHuggingPriority", "0", Removed},
    {"view", "verticalCompressionResistancePriority", "0", Removed},
    {"view", "restorationIdentifier", nullptr, Removed},
    {"view", "insetsLayoutMarginsFromSafeArea", "x", Removed},
    {"view", "layoutMarginsFollowReadableWidth", "x", Removed},
    {"view", "preservesSuperviewLayoutMargins", "x", Removed},
    // Both change nothing for a view that no constraint is about.
    {"view", "fixedFrame", "x", NoOther},
    {"view", "translatesAutoresizingMaskIntoConstraints", "x", NoOther},
    {"autoresizingMask", "flexibleMinX", "x", Removed},
    {"autoresizingMask", "widthSizable", "x", NoOther},
    {"autoresizingMask", "flexibleMaxX", "x", Removed},
    {"autoresizingMask", "flexibleMinY", "x", Removed},
    {"autoresizingMask", "heightSizable", "x", NoOther},
    {"autoresizingMask", "flexibleMaxY", "x", Removed},
    {"directionalEdgeInsets", "key", "x", NoOther},
    {"directionalEdgeInsets", "top", "x", "3"},
    {"directionalEdgeInsets", "leading", "x", "3"},
    {"directionalEdgeInsets", "bottom", "x", "3"},
    {"directionalEdgeInsets", "trailing", "x", "3"},
    {"imageView", "contentMode", "x", "center"},
    {"imageView", "tag", "x", Removed},
    {"imageView", "semanticContentAttribute", "x", Removed},
    {"freeformSimulatedSizeMetrics", "key", "x", NoOther},
    {"userDefinedRuntimeAttribute", "type", "x", NoOther},
    {"userDefinedRuntimeAttribute", "keyPath", "", "other"},
    // A value that a string and a boolean take.
    {"userDefinedRuntimeAttribute", "value", nullptr, "NO"},
    {"integer", "key", "x", NoOther},
    {"integer", "value", "x", "77"},
    {"real", "key", "x", NoOther},
    {"real", "value", "x", "77"},
    {"string", "key", "x", NoOther},
    {"point", "key", "x", NoOther},
    {"point", "x", "x", "3"},
    {"point", "y", "x", "3"},
    {"size", "key", "x", NoOther},
    {"size", "width", "x", "7"},
    {"size", "height", "x", "7"},
    {"rect", "x", "x", "7"},
    {"rect", "y", "x", "7"},
    {"rect", "width", "x", "7"},
    {"rect", "height", "x", "7"},
    {"accessibility", "key", "x", NoOther},
    {"accessibility", "hint", nullptr, "other"},
    {"accessibility", "identifier", nullptr, "other"},
    {"accessibility", "label", nullptr, "other"},
    {"accessibilityTraits", "key", "x", NoOther},
    {"accessibilityTraits", "none", "x", NoOther},
    {"accessibilityTraits", "button", "x", Removed},
    {"accessibilityTraits", "link", "x", Removed},
    {"accessibilityTraits", "image", "x", Removed},
    {"accessibilityTraits", "selected", "x", Removed},
    {"accessibilityTraits", "playsSound", "x", Removed},
    {"accessibilityTraits", "keyboardKey", "x", Removed},
    {"accessibilityTraits", "staticText", "x", Removed},
    {"accessibilityTraits", "summaryElement", "x", Removed},
    {"accessibilityTraits", "notEnabled", "x", Removed},
    {"accessibilityTraits", "updatesFrequently", "x", Removed},
    {"accessibilityTraits", "searchField", "x", Removed},
    {"accessibilityTraits", "startsMediaSession", "x", Removed},
    {"accessibilityTraits", "adjustable", "x", Removed},
    {"accessibilityTraits", "allowsDirectInteraction", "x", Removed},
    {"accessibilityTraits", "causesPageTurn", "x", Removed},
    {"accessibilityTraits", "header", "x", Removed},
    {"bool", "key", "x", NoOther},
    {"bool", "value", "x", "NO"},
    {"tapGestureRecognizer", "enabled", "x", "YES"},
    {"tapGestureRecognizer", "cancelsTouchesInView", "x", "YES"},
    {"tapGestureRecognizer", "delaysTouchesBegan", "x", "NO"},
    {"tapGestureRecognizer", "delaysTouchesEnded", "x", "YES"},
    {"tapGestureRecognizer", "numberOfTapsRequired", "0", "4"},
    {"tapGestureRecognizer", "numberOfTouchesRequired", "0", "4"},
    {"outletCollection", "appends", "x", NoOther},
    {"connections", "key", "x", NoOther},
    {"outlet", "property", "", "other"},
    {"outlet", "destination", "x", NoOther},
    {"outletCollection", "property", "", NoOther},
    {"outletCollection", "destination", "x", NoOther},
    // The entries of one collection have to agree.
    {"outletCollection", "collectionClass", "NSSet", NoOther},
    {"action", "selector", "", "other:"},
    {"action", "destination", "x", NoOther},
    {"action", "eventType", "x", "editingDidEnd"},
};
