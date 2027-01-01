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

// The document and its objects.

#include "changes.h"

const std::vector<Attribute> DocumentAttributes = {
    {"document", "type", "x", NoOther},
    {"document", "version", "2.0", NoOther},
    {"document", "targetRuntime", "x", NoOther},
    {"document", "useAutolayout", "NO", NoOther},
    {"document", "propertyAccessControl", "x", NoOther}, // no effect: sweep
    {"deployment", "identifier", "x", NoOther},
    {"plugIn", "identifier", "x", NoOther},
    {"capability", "name", "x", NoOther},
    {"capability", "minToolsVersion", "x", NoOther},
    {"application", "id", nullptr, NoOther},
    {"customObject", "customClass", nullptr, "Other"},
    {"customObject", "customModule", nullptr, "Other"},
    {"customObject", "customModuleProvider", "x", Removed},
    {"customObject", "sceneMemberID", "x", NoOther},
    {"userDefaultsController", "representsSharedInstance", "x", Removed},
    {"userDefaultsController", "appliesImmediately", "x", Removed},
    {"document", "useTraitCollections", "NO", NoOther},
    {"document", "useSafeAreas", "x", NoOther},
    {"document", "colorMatched", "x", NoOther},
    {"document", "initialViewController", "x", NoOther},
    {"document", "launchScreen", "x", NoOther}, // no effect: measured
    {"adaptation", "id", "x", NoOther},
    {"device", "orientation", "landscape", NoOther},
    {"device", "appearance", "x", NoOther}, // no effect: Apple's outputs
    {"viewController", "sceneMemberID", "x", NoOther},
    {"viewController", "customClass", "", "Other"},
    {"viewController", "customModule", nullptr, "Other"},
    {"viewController", "customModuleProvider", "x", NoOther},
    {"viewController", "storyboardIdentifier", nullptr, "Other"},
    {"viewController", "useStoryboardIdentifierAsRestorationIdentifier", "x",
     "NO"},
    {"viewController", "restorationIdentifier", nullptr, Removed},
    {"viewController", "title", nullptr, "Other"},
    {"view", "translatesAutoresizingMaskIntoConstraints", "x", Removed},
    {"freeformSimulatedSizeMetrics", "key", "x", NoOther},
    {"accessibility", "key", "x", NoOther},
    {"accessibility", "label", nullptr, "Other"},
    {"simulatedStatusBarMetrics", "key", "x", NoOther},
    {"placeholder", "placeholderIdentifier", "x", NoOther},
    {"placeholder", "sceneMemberID", "x", NoOther},
};
