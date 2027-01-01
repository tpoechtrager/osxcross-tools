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
    {"device", "orientation", "x", NoOther},
    {"device", "layout", "x", NoOther},
    {"device", "appearance", "x", NoOther}, // no effect: Apple's outputs
    {"tableViewController", "sceneMemberID", "x", NoOther},
    {"tableViewController", "customClass", "", "Other"},
    {"tableViewController", "customModule", nullptr, "Other"},
    {"tableViewController", "customModuleProvider", "x", NoOther},
    {"tableViewController", "storyboardIdentifier", nullptr, "Other"},
    {"tableViewController", "title", nullptr, "Other"},
    {"tableViewController", "definesPresentationContext", "x", Removed},
    {"tableViewController", "clearsSelectionOnViewWillAppear", "x", Removed},
    {"tableViewController", "autoresizesArchivedViewToFullSize", "x",
     Removed},
    {"tableViewController", "automaticallyAdjustsScrollViewInsets", "x",
     Removed},
    {"tableViewController", "useStoryboardIdentifierAsRestorationIdentifier",
     "x", "NO"},
    {"collectionViewController", "sceneMemberID", "x", NoOther},
    {"collectionViewController", "storyboardIdentifier", nullptr, "Other"},
    {"collectionViewController", "title", nullptr, "Other"},
    {"collectionViewController", "definesPresentationContext", "x", Removed},
    {"collectionViewController", "automaticallyAdjustsScrollViewInsets", "x",
     Removed},
    {"collectionViewController", "clearsSelectionOnViewWillAppear", "x",
     Removed},
    {"collectionViewController", "autoresizesArchivedViewToFullSize", "x",
     Removed},
    {"tableView", "key", "x", NoOther},
    {"collectionView", "key", "x", NoOther},
    {"tableViewSection", "headerTitle", nullptr, "Other"},
    {"tableViewSection", "footerTitle", nullptr, "Other"},
    {"refreshControl", "key", "x", NoOther},
    {"refreshControl", "enabled", "x", NoOther},
    {"refreshControl", "contentHorizontalAlignment", "x", NoOther},
    {"refreshControl", "contentVerticalAlignment", "x", NoOther},
    {"refreshControl", "opaque", "x", NoOther},
    {"refreshControl", "multipleTouchEnabled", "x", Removed},
    {"refreshControl", "contentMode", "x", Removed},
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
    {"windowController", "sceneMemberID", "x", NoOther},
    {"windowController", "customClass", "", "Other"},
    {"windowController", "customModule", nullptr, "Other"},
    {"windowController", "customModuleProvider", "x", NoOther},
    {"windowController", "storyboardIdentifier", nullptr, "Other"},
    {"window", "key", "x", NoOther},
    {"segue", "destination", "x", NoOther},
    {"segue", "kind", "x", NoOther},
    {"segue", "relationship", "x", NoOther},
    {"freeformSimulatedSizeMetrics", "key", "x", NoOther},
    {"accessibility", "key", "x", NoOther},
    {"accessibility", "label", nullptr, "Other"},
    {"simulatedStatusBarMetrics", "key", "x", NoOther},
    {"placeholder", "placeholderIdentifier", "x", NoOther},
    {"placeholder", "sceneMemberID", "x", NoOther},
};
