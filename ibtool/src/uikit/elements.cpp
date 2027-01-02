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

#include "uikit/bar-items.h"
#include "uikit/bars.h"
#include "uikit/buttons.h"
#include "uikit/cells.h"
#include "uikit/collection-views.h"
#include "uikit/containers.h"
#include "uikit/controllers.h"
#include "uikit/controls.h"
#include "uikit/gestures.h"
#include "uikit/guides.h"
#include "uikit/image-views.h"
#include "uikit/labels.h"
#include "uikit/other-controllers.h"
#include "uikit/proxies.h"
#include "uikit/scroll-views.h"
#include "uikit/stack-views.h"
#include "uikit/static-cells.h"
#include "uikit/table-views.h"
#include "uikit/text-fields.h"
#include "uikit/text-views.h"
#include "uikit/views.h"
#include "uikit/visual-effects.h"

namespace uikit {

namespace {

// Every view of a XIB can have no width or height. views.cpp refuses the cases
// that are not supported.
const unsigned View =
    nib::AsObject | nib::AsSubview | nib::IsView | nib::MayBeEmpty;

const unsigned Recognizer = nib::AsObject | nib::IsRecognizer;

} // unnamed namespace

const nib::Element Elements[] = {
    {"placeholder", "UIProxyObject", makeProxyObject, fillProxyObject,
     nib::AsObject, nullptr, nullptr},
    {"view", "UIView", makeView, fillView,
     View | nib::MayLackID,
     "viewController/view collectionViewCell/contentView "
     "visualEffectView/contentView navigationItem/titleView "
     "barButtonItem/customView",
     "subviews"},
    {"containerView", "UIView", makeViewObject, fillContainerView, View,
     nullptr, nullptr},
    {"imageView", "UIImageView", makeViewObject, fillImageView, View,
     "navigationItem/titleView", nullptr},
    {"tapGestureRecognizer", "UITapGestureRecognizer", makeViewObject,
     fillTapRecognizer, Recognizer, nullptr, nullptr},
    {"pongPressGestureRecognizer", "UILongPressGestureRecognizer",
     makeViewObject, fillLongPressRecognizer, Recognizer, nullptr, nullptr},
    {"panGestureRecognizer", "UIPanGestureRecognizer",
     makeViewObject, fillPanRecognizer, Recognizer, nullptr, nullptr},
    {"screenEdgePanGestureRecognizer", "UIScreenEdgePanGestureRecognizer",
     makeViewObject, fillScreenEdgeRecognizer, Recognizer, nullptr, nullptr},
    {"swipeGestureRecognizer", "UISwipeGestureRecognizer",
     makeViewObject, fillSwipeRecognizer, Recognizer, nullptr, nullptr},
    {"pinchGestureRecognizer", "UIPinchGestureRecognizer",
     makeViewObject, fillPlainRecognizer, Recognizer, nullptr, nullptr},
    {"rotationGestureRecognizer", "UIRotationGestureRecognizer",
     makeViewObject, fillPlainRecognizer, Recognizer, nullptr, nullptr},
    {"label", "UILabel", makeViewObject, fillLabel,
     View, nullptr, nullptr},
    {"stackView", "UIStackView", makeViewObject, fillStackView,
     View, nullptr, "subviews"},
    {"button", "UIButton", makeViewObject, fillButton, View,
     "barButtonItem/customView", nullptr},
    {"scrollView", "UIScrollView", makeViewObject, fillScrollView, View,
     nullptr, "subviews"},
    {"activityIndicatorView", "UIActivityIndicatorView", makeViewObject,
     fillActivityIndicator, View, nullptr, nullptr},
    {"switch", "UISwitch", makeViewObject, fillSwitch, View, nullptr, nullptr},
    {"progressView", "UIProgressView", makeViewObject, fillProgressView, View,
     nullptr, nullptr},
    {"slider", "UISlider", makeViewObject, fillSlider, View, nullptr, nullptr},
    {"tableView", "UITableView", makeViewObject, fillTableView, View,
     "tableViewController/view", nullptr},
    {"collectionView", "UICollectionView", makeViewObject, fillCollectionView,
     View, "collectionViewController/view", nullptr},
    {"textField", "UITextField", makeViewObject, fillTextField, View,
     nullptr, nullptr},
    {"textView", "UITextView", makeViewObject, fillTextView, View, nullptr,
     nullptr},
    {"visualEffectView", "UIVisualEffectView", makeViewObject,
     fillVisualEffectView, View, nullptr, nullptr},
    {"collectionViewFlowLayout", "UICollectionViewFlowLayout", makeViewObject,
     fillFlowLayout, 0, "collectionView/collectionViewLayout", nullptr},
    {"collectionViewLayout", "UICollectionViewLayout", makeViewObject,
     fillCustomLayout, 0, "collectionView/collectionViewLayout", nullptr},
    {"viewLayoutGuide", "UILayoutGuide", makeGuideObject, fillLayoutGuide, 0,
     "view/safeArea label/safeArea navigationBar/safeArea "
     "collectionViewCell/safeArea "
     "collectionReusableView/safeArea tableView/safeArea "
     "collectionView/safeArea scrollView/contentLayoutGuide "
     "scrollView/frameLayoutGuide",
     nullptr},
    {"constraint", "NSLayoutConstraint", nib::makePlain, nullptr, 0,
     "constraints/", nullptr},
    {"tableViewCell", "UITableViewCell", makeViewObject, fillTableViewCell,
     nib::AsObject | nib::IsView, "cells/", nullptr},
    {"sections", "UITableViewDataSource", nib::makePlain, fillStaticSections,
     nib::MayLackID, "tableView/", nullptr},
    {"tableViewSection", "UITableViewSection", nib::makePlain,
     fillStaticSection, 0, "sections/", nullptr},
    {"tableViewCellContentView", "UITableViewCellContentView", makeViewObject,
     fillContentView, nib::IsView | nib::MayBeEmpty,
     "tableViewCell/contentView", "subviews"},
    {"collectionViewCell", "UICollectionViewCell", makeViewObject,
     fillCollectionViewCell, nib::AsObject | nib::IsView, nullptr, nullptr},
    {"collectionViewCellContentView", "UIView", makeViewObject,
     fillContentView, nib::IsView | nib::MayBeEmpty,
     "collectionViewCell/contentView", "subviews"},
    {"collectionReusableView", "UICollectionReusableView", makeViewObject,
     fillReusableView, nib::AsObject | nib::IsView, nullptr, "subviews"},
    {"viewController", "UIViewController", makeController, fillController,
     nib::AsObject, nullptr, nullptr},
    {"navigationController", "UINavigationController", makeController,
     fillContainer, nib::AsObject, nullptr, nullptr},
    {"tabBarController", "UITabBarController", makeController, fillContainer,
     nib::AsObject, nullptr, nullptr},
    // A hosting controller is written as a plain view controller.
    {"hostingController", "UIViewController", makeController, fillController,
     nib::AsObject, nullptr, nullptr},
    {"splitViewController", "UISplitViewController", makeController,
     fillContainer, nib::AsObject, nullptr, nullptr},
    {"avPlayerViewController", "AVPlayerViewController", makeController,
     fillPlayerController, nib::AsObject, nullptr, nullptr},
    {"pageViewController", "UIPageViewController", makeController,
     fillPageController, nib::AsObject, nullptr, nullptr},
    {"navigationBar", "UINavigationBar", nib::makePlain, fillBar, 0,
     "navigationController/navigationBar", nullptr},
    {"tabBar", "UITabBar", nib::makePlain, fillBar,
     0, "tabBarController/tabBar",
     nullptr},
    {"toolbar", "UIToolbar", nib::makePlain, fillToolbar, 0,
     "navigationController/toolbar", nullptr},
    {"navigationItem", "UINavigationItem", nib::makePlain, fillNavigationItem,
     0,
     "viewController/navigationItem navigationController/navigationItem "
     "tableViewController/navigationItem "
     "collectionViewController/navigationItem "
     "hostingController/navigationItem pageViewController/navigationItem",
     nullptr},
    {"barButtonItem", "UIBarButtonItem", nib::makePlain, fillBarButtonItem, 0,
     "navigationItem/leftBarButtonItem navigationItem/rightBarButtonItem "
     "navigationItem/backBarButtonItem leftBarButtonItems/ "
     "rightBarButtonItems/ toolbarItems/",
     nullptr},
    {"tabBarItem", "UITabBarItem", nib::makePlain, fillTabBarItem, 0,
     "viewController/tabBarItem navigationController/tabBarItem "
     "tableViewController/tabBarItem collectionViewController/tabBarItem "
     "hostingController/tabBarItem pageViewController/tabBarItem",
     nullptr},
    {"tableViewController", "UITableViewController", makeController,
     fillController, nib::AsObject, nullptr, nullptr},
    {"collectionViewController", "UICollectionViewController", makeController,
     fillController, nib::AsObject, nullptr, nullptr},
    {"refreshControl", "UIRefreshControl", makeViewObject, fillRefreshControl,
     nib::IsView, "tableViewController/refreshControl", nullptr},
    {"viewControllerPlaceholder", "UIStoryboardViewControllerPlaceholder",
     makeViewObject, fillControllerReference, nib::AsObject, nullptr, nullptr},
};

const size_t ElementCount = sizeof(Elements) / sizeof(Elements[0]);

} // namespace uikit
