#!/usr/bin/env python3
#
# Writes the class rules of common/formats/resources/object-graph.h, one file
# for AppKit and one for UIKit, from a folder with outputs of Apple's ibtool.
#
# usage: make-class-rules.py <reference directory> <output directory>
#
# The reference directory has the NIBs of the runs in pass1 to pass4, targets,
# options/out and options/xib-menu/out. All of them are read, also the archives
# that are embedded in others. A missing folder is an error.
#
# For each class the script finds the order of the keys that all archives
# agree on, the type of each key, the fallback classes and whether references
# are conditional. It stops if a class has no single order, a key has two types
# or a class has other fallback classes than in its table. The tables below are
# written by hand; that the data shows no equal copies of a class is not enough
# to call it shared.
#
# Copyright (C) 2026 by Thomas Poechtrager
# SPDX-License-Identifier: GPL-2.0-only
#
# This program is free software; you can redistribute it and/or modify it under
# the terms of the GNU General Public License version 2 as published by the
# Free Software Foundation, with an exception for OpenSSL; see common/COPYING.

import collections
import graphlib
import os
import re
import struct
import sys

# Equal objects are archived once.
SHARED = {
    "NSButtonImageSource", "NSColorSpace", "NSCursor", "NSCustomResource",
    "NSLocalizableString", "NSNumber", "NSString", "UIFont",
    "UIImageNibPlaceholder",
}

# The class that a system without the class of the key loads instead.
FALLBACK = {
    "NSNibAuxiliaryActionConnector": "NSNibConnector",
    "NSSearchToolbarItem": "NSToolbarItem",
    "UIColor": "NSColor",
    "UIFont": "NSFont",
    "UITableViewCellContentView": "UIView",
    "_UILayoutGuide": "UIView",
    "_UILayoutSupportConstraint": "NSLayoutConstraint",
}

# Conditional references: keys of any class of AppKit, and keys of one class.
CONDITIONAL = {"NSControlView", "NSNextKeyView", "NSNextResponder",
               "NSSuperview"}
CONDITIONAL_OF = {
    ("NSMenuItem", "NSMenu"),
    ("NSMenuItem", "NSTarget"),
    ("NSTableColumn", "NSTableView"),
    ("NSTabViewItem", "NSTabView"),
    ("UINavigationItem", "UINavigationBar"),
}

# Classes with another order of the keys before macOS 11.0. Their rules for
# these systems have "@10" behind the name.
OLD = {"NSOutlineView", "NSTableView"}

SWAPPERS = {"NSClassSwapper", "UIClassSwapper"}

# Orders that were measured with own documents, for keys that the outputs of
# the reference do not have together: what all views of iOS can have. A "|"
# in MEASURED separates orders that say nothing about each other.
VIEW_KEYS = """UIBounds:D UICenter:D UISubviews:r UIBackgroundColor:r
    UIDeepDrawRect:b UIOpaque:b UIHidden:b UITag:i UIUserInteractionDisabled:b
    UIMultipleTouchEnabled:b UIAutoresizeSubviews:b UIAutoresizingMask:i
    UIAlpha:f UIClearsContextBeforeDrawing:b UIContentMode:i UIClipsToBounds:b
    UITintColor:r UIViewDoesNotTranslateAutoresizingMaskIntoConstraints:b
    UIViewAutolayoutConstraints:r UIViewLayoutGuides:r
    UIViewContentHuggingPriority:r UIViewContentCompressionResistancePriority:r
    UIViewLayoutMargins:D UIViewLayoutMarginsFollowReadableWidth:b
    UIViewPreservesSuperviewMargins:b UIViewPreservesSpecificSuperviewMargins:i
    UIViewLayoutMarginsAreDirectional:b UIViewInsetsLayoutMarginsFromSafeArea:i
    UIRestorationIdentifier:r UIViewSemanticContentAttribute:i
    UIViewLargeContentStoredProperties:r"""
CONTROLLER_KEYS = """UITitle:r UITabBarItem:r UINavigationItem:r
    UIExternalObjectsTableForViewLoading:r UINibName:r
    UIStoryboardIdentifier:r UIRestorationIdentifier:r UIParentViewController:r
    UIAutoresizesArchivedViewToFullSize:b UIToolbarItems:r
    UIStoryboardSegueTemplates:r UITopLevelObjectsToKeepAliveFromStoryboard:r
    UIDefinesPresentationContext:b UIModalTransitionStyle:i
    UIModalPresentationStyle:i UIHidesBottomBarWhenPushed:b
    UIKeyEdgesForExtendedLayout:i UIKeyExtendedLayoutIncludesOpaqueBars:i
    UIKeyAutomaticallyAdjustsScrollViewInsets:i
    UIClearsSelectionOnViewWillAppear:b"""
GESTURE_KEYS = """UIGestureRecognizer.disabled:b
        UIGestureRecognizer.cancelsTouchesInView:b
        UIGestureRecognizer.delaysTouchesBegan:b
        UIGestureRecognizer.delaysTouchesEnded:b
        UIGestureRecognizer.allowedTouchTypes:i
        UIGestureRecognizer.requiresExclusiveTouchType:b"""
# The identifier and the mask flag of a view, and what follows them in a view
# that has constraints or priorities.
IDENTIFIED = "NSReuseIdentifierKey:r NSDoNotTranslateAutoresizingMask:b"
NAMED = IDENTIFIED + " NSViewConstraints:r NSHuggingPriority:r"

MEASURED = {
    # A symbol configuration with a scale and a point size.
    ("uikit", "UIImageSymbolConfiguration"): "UISymbolScale:i UIPointSize:f "
        "UISymbolWeight:i UITextStyle:r",
    # Fields in storyboards below macOS 15.0.
    ("appkit", "NSComboBox"): NAMED + " | "
        "NSTextFieldAlignmentRectInsetsVersion:i "
        "NSTextFieldLineBreakStrategyVersion:i NSLineBreakStrategy:i "
        "NSAllowsWritingTools:b",
    ("appkit", "NSSearchField"): NAMED + " | "
        "NSTextFieldAlignmentRectInsetsVersion:i "
        "NSTextFieldLineBreakStrategyVersion:i NSLineBreakStrategy:i "
        "NSAllowsWritingTools:b",
    ("appkit", "NSSecureTextField"): NAMED + " | "
        "NSTextFieldAlignmentRectInsetsVersion:i "
        "NSTextFieldLineBreakStrategyVersion:i NSLineBreakStrategy:i "
        "NSAllowsWritingTools:b",
    ("appkit", "NSTokenField"): "NSTextFieldAlignmentRectInsetsVersion:i "
        "NSTextFieldLineBreakStrategyVersion:i NSLineBreakStrategy:i "
        "NSAllowsWritingTools:b",
    ("appkit", "NSImageView"): NAMED,
    ("appkit", "NSPopUpButton"): NAMED,
    ("appkit", "NSProgressIndicator"): NAMED,
    ("appkit", "NSScrollView"): NAMED,
    ("appkit", "NSSegmentedControl"): NAMED,
    ("appkit", "NSSlider"): NAMED,
    ("appkit", "NSSplitView"): IDENTIFIED,
    ("appkit", "NSStepper"): NAMED,
    ("appkit", "NSTabView"): IDENTIFIED,
    # Apple writes both for a constraint with a priority and an identifier,
    # which no output of the reference has.
    ("appkit", "NSLayoutConstraint"):
        "NSShouldBeArchived:b NSPriority:i NSLayoutIdentifier:r NSConstant:d",
    ("uikit", "NSLayoutConstraint"):
        "NSShouldBeArchived:b NSPriority:i NSLayoutIdentifier:r NSConstant:d",
    ("uikit", "UIButton"): VIEW_KEYS + """ UIHighlighted:b UISelected:b
        UIDisabled:b UIContentVerticalAlignment:i
        UIContentVerticalAlignment2:i UIContentHorizontalAlignment:i
        UIPointerInteractionEnabled:b UIButtonStatefulContent:r
        UILineBreakMode:i UIReversesTitleShadowWhenHighlighted:b
        UIShowsTouchWhenHighlighted:b UIAdjustsImageWhenHighlighted:b
        UIAdjustsImageWhenDisabled:b UIButtonType:i
        UIAdjustsImageSizeForAccessibilityContentSizeCategory:b UIFont:r
        UIButtonRole:i UIContentEdgeInsets:D UITitleEdgeInsets:D
        UITitleShadowOffset:D UIImageEdgeInsets:D UIBehavioralStyle:i
        UIButtonConfiguration:r""",
    ("uikit", "UIButtonContent"): "UITitle:r UIImage:r UIBackgroundImage:r "
                                  "UITitleColor:r UIShadowColor:r",
    ("uikit", "UIScrollView"): VIEW_KEYS + """
        UIScrollViewIndicatorInsetAdjustmentBehavior:i UIIndicatorStyle:i
        UIBounceEnabled:b UIShowsHorizontalScrollIndicator:b
        UIShowsVerticalScrollIndicator:b UIScrollDisabled:b
        UIDelaysContentTouches:b UICanCancelContentTouches:b UIPagingEnabled:b
        UIBouncesZoom:b UIAlwaysBounceVertical:b UIAlwaysBounceHorizontal:b
        UIDirectionalLockEnabled:b UIMinimumZoomScale:f UIMaximumZoomScale:f
        UIKeyboardDismissMode:i UIScrollViewContentInsetAdjustmentBehavior:i""",
    # Its only tint color is the one of the newer styles, after the own keys.
    ("uikit", "UIActivityIndicatorView"):
        VIEW_KEYS.replace(" UITintColor:r", "") + """
        UIActivityIndicatorViewStyle-Modern:i UIActivityIndicatorViewStyle:i
        UIHidesWhenStopped:b UIAnimating:b UIColor:r UITintColor:r""",
    ("uikit", "UISwitch"): VIEW_KEYS + """ UIDisabled:b
        UIContentVerticalAlignment:i UIContentVerticalAlignment2:i
        UIContentHorizontalAlignment:i UISwitchEnabled:b UISwitchOn:b
        UISwitchOnTintColor:r UISwitchTintColor:r UISwitchThumbTintColor:r""",
    ("uikit", "UIProgressView"): VIEW_KEYS + """ UIProgress:f
        UIProgressProgressTintColor:r UIProgressViewStyle:i
        UIProgressTrackTintColor:r""",
    ("uikit", "UISlider"): VIEW_KEYS + """ UIDisabled:b
        UIContentVerticalAlignment:i UIContentVerticalAlignment2:i
        UIContentHorizontalAlignment:i UIValue:f UIMinValue:f UIMaxValue:f
        UIContinuous:b UIMinimumValueImage:r UIMaximumValueImage:r
        UIMinimumTintColor:r UIMaximumTintColor:r UIThumbTintColor:r
        UIBehavioralStyle:i""",
    ("uikit", "UIImageView"): VIEW_KEYS + " UIImage:r",
    ("uikit", "UITableViewController"): CONTROLLER_KEYS,
    ("uikit", "UICollectionViewController"): CONTROLLER_KEYS,
    ("uikit", "UILabel"): VIEW_KEYS + """ UIText:r
        UIAdjustsFontForContentSizeCategory:b UIFont:r UITextColor:r
        UIHighlightedColor:r UIShadowOffset:D UINumberOfLines:i
        UIBaselineAdjustment:i UIAdjustsFontSizeToFit:b UIMinimumFontSize:f
        UILineBreakMode:i UITextAlignment:i UIMinimumScaleFactor:f
        UIAdjustsLetterSpacingToFit:b UIPreferredMaxLayoutWidth:f
        UIDisableUpdateTextColorOnTraitCollectionChange:b""",
    ("uikit", "UIStackView"): VIEW_KEYS + """ UIStackViewArrangedSubviews:r
        UIStackViewAxis:i UIStackViewDistribution:i UIStackViewAlignment:i
        UIStackViewSpacing:d UIStackViewBaselineRelative:b
        UIStackViewLayoutMarginsRelative:b""",
    ("uikit", "UIView"): VIEW_KEYS,
    ("uikit", "UITableViewCell"): VIEW_KEYS.replace(
        "UIBackgroundColor:r",
        "UIBackgroundColor:r UIDidEncodeCompatibilityBackgroundColor:b") + """
        UIReuseIdentifier:r UIShowsReorderControl:b UITableViewCellStyle:i
        UIIndentationLevel:i UISelectionStyle:i UIAccessoryType:i
        UIEditingAccessoryType:i UIIndentationWidth:f
        UITableCellBackgroundColorSet:b UISeparatorInset:D UIFocusStyle:i
        UISystemBackgroundView:r UIContentConfigurationIdentifier:r
        UIContentConfigurationView:r UIContentView:r UITextLabel:r
        UIDetailTextLabel:r UIImageView:r""",
    ("uikit", "UITableViewCellContentView"): VIEW_KEYS,
    ("uikit", "UICollectionViewCell"): VIEW_KEYS + """
        UIReuseIdentifier:r UISystemBackgroundView:r
        UIContentConfigurationView:r UIContentView:r""",
    ("uikit", "UICollectionReusableView"): VIEW_KEYS
        + " UIReuseIdentifier:r",
    ("uikit", "UITableView"): VIEW_KEYS + """
        UIScrollViewIndicatorInsetAdjustmentBehavior:i UIIndicatorStyle:i
        UIBounceEnabled:b UIShowsHorizontalScrollIndicator:b UIScrollDisabled:b
        UIDelaysContentTouches:b UICanCancelContentTouches:b UIPagingEnabled:b
        UIBouncesZoom:b UIAlwaysBounceVertical:b UIAlwaysBounceHorizontal:b
        UIDirectionalLockEnabled:b UIMinimumZoomScale:f UIMaximumZoomScale:f
        UIKeyboardDismissMode:i UIScrollViewContentInsetAdjustmentBehavior:i
        UITableViewStyle:i UIStyle:i UISeparatorStyle:i
        UISeparatorStyleIOS5AndLater:i UISeparatorStyleIOS9AndLater:i
        UIPrefetchingEnabled:b UIRowHeight:f UISectionHeaderHeight:f
        UISectionFooterHeight:f UIEstimatedRowHeight:f
        UIEstimatedSectionHeaderHeight:f UIEstimatedSectionFooterHeight:f
        UIFillerRowHeight:d UISectionHeaderTopPadding:d UIAllowsSelection:b
        UIAllowsSelectionDuringEditing:b UIAllowsMultipleSelection:b
        UIAllowsMultipleSelectionDuringEditing:b
        UICellLayoutMarginsFollowReadableWidth:b
        UIInsetsContentViewsToSafeArea:b UISeparatorColor:r
        UISectionIndexBackgroundColor:r UISeparatorInset:D
        UISeparatorInsetReference:i""",
    ("uikit", "UICollectionView"): VIEW_KEYS + """
        UIScrollViewIndicatorInsetAdjustmentBehavior:i UIIndicatorStyle:i
        UIBounceEnabled:b UIShowsHorizontalScrollIndicator:b
        UIShowsVerticalScrollIndicator:b UIScrollDisabled:b
        UIDelaysContentTouches:b UICanCancelContentTouches:b UIPagingEnabled:b
        UIBouncesZoom:b UIAlwaysBounceVertical:b UIAlwaysBounceHorizontal:b
        UIDirectionalLockEnabled:b UIMinimumZoomScale:f UIMaximumZoomScale:f
        UIDelegate:r UIKeyboardDismissMode:i
        UIScrollViewContentInsetAdjustmentBehavior:i UICollectionLayout:r
        UIAllowsUserInitiatedMultipleSelection:b
        UICollectionViewPrefetchingEnabled:b UISpringLoaded:b""",
    ("uikit", "UIVisualEffectView"): VIEW_KEYS.replace(
        "UIAutoresizingMask:i",
        "UIAutoresizingMask:i UIShouldNotAdaptToMaterials:b") + """
        UIVisualEffectViewEffect:r UIVisualEffectViewGroupName:r
        UIVisualEffectViewContentView:r""",
    ("uikit", "_UIVisualEffectContentView"): VIEW_KEYS.replace(
        "UIAutoresizingMask:i",
        "UIAutoresizingMask:i UIShouldNotAdaptToMaterials:b"),
    ("uikit", "UITextField"): VIEW_KEYS + """ UIHighlighted:b UISelected:b
        UIDisabled:b UIContentVerticalAlignment:i
        UIContentVerticalAlignment2:i UIContentHorizontalAlignment:i
        UIAdjustsFontForContentSizeCategory:b UIFont:r UIPlaceholder:r
        UITextAlignment:i UIText:r UITextColor:r UIBorderStyle:i
        UIClearsOnBeginEditing:b UIAdjustsFontSizeToFit:b UIMinimumFontSize:f
        UIClearButtonMode:i UIClearButtonOffset:D UIAutocapitalizationType:i
        UIAutocorrectionType:i UISpellCheckingType:i UIKeyboardAppearance:i
        UIKeyboardType:i UIReturnKeyType:i UIEnablesReturnKeyAutomatically:b
        UISecureTextEntry:b UITextContentType:r UITextSmartInsertDeleteType:i
        UITextSmartQuotesType:i UITextSmartDashesType:i
        UITextInlinePredictionType:i
        UIDisableTextColorUpdateOnTraitCollectionChange:b
        UIRoundedRectBackgroundCornerRadius:d""",
    ("uikit", "UITextView"): VIEW_KEYS + """
        UIScrollViewIndicatorInsetAdjustmentBehavior:i UIIndicatorStyle:i
        UIBounceEnabled:b UIShowsHorizontalScrollIndicator:b
        UIShowsVerticalScrollIndicator:b UIScrollDisabled:b
        UIDelaysContentTouches:b UICanCancelContentTouches:b UIPagingEnabled:b
        UIBouncesZoom:b UIAlwaysBounceVertical:b UIAlwaysBounceHorizontal:b
        UIDirectionalLockEnabled:b UIMinimumZoomScale:f UIMaximumZoomScale:f
        UIKeyboardDismissMode:i UIScrollViewContentInsetAdjustmentBehavior:i
        UIText:r UIAttributedText:r UIAdjustsFontForContentSizeCategory:b
        UIFont:r UITextColor:r UITextAlignment:i UIEditable:b
        UIDataDetectorTypes:i UISelectable:b UIAutocapitalizationType:i
        UIAutocorrectionType:i UISpellCheckingType:i UIKeyboardType:i
        UIKeyboardAppearance:i UIReturnKeyType:i
        UIEnablesReturnKeyAutomatically:b UITextContentType:r
        UITextSmartInsertDeleteType:i UITextSmartQuotesType:i
        UITextSmartDashesType:i UITextViewTextKitCodingFlavor:i
        UITextHighlightAttributes:r UITextAllowsNumberPadPopover:b""",
    ("uikit", "UICollectionViewFlowLayout"):
        "UIInteritemSpacing:f UILineSpacing:f UIItemSize:D "
        "UIHeaderReferenceSize:D UIFooterReferenceSize:D UISectionInset:D "
        "UIScrollDirection:i",
    ("uikit", "UIRuntimeAccessibilityConfiguration"):
        "UIAccessibileObject:r UIAccessibilityHint:r "
        "UIAccessibilityIdentifier:r UIAccessibilityLabel:r "
        "UIAccessibilityTraits:r UIIsAccessibilityElement:r",
    ("uikit", "UIPanGestureRecognizer"): GESTURE_KEYS + """
        UIPanGestureRecognizer.minimumNumberOfTouches:i
        UIPanGestureRecognizer.maximumNumberOfTouches:i
        UIPanGestureRecognizer.allowedScrollTypesMask:i""",
    ("uikit", "UIScreenEdgePanGestureRecognizer"): GESTURE_KEYS + """
        UIPanGestureRecognizer.minimumNumberOfTouches:i
        UIPanGestureRecognizer.maximumNumberOfTouches:i
        UIPanGestureRecognizer.allowedScrollTypesMask:i
        UIScreenEdgePanGestureRecognizer.edges:i""",
    ("uikit", "UILongPressGestureRecognizer"): GESTURE_KEYS + """
        UILongPressGestureRecognizer._imp:r
        UILongPressGestureRecognizer.numberOfTouchesRequired:i
        UILongPressGestureRecognizer.minimumPressDuration:f
        UILongPressGestureRecognizer.allowableMovement:f""",
    ("uikit", "UISwipeGestureRecognizer"): GESTURE_KEYS + """
        UISwipeGestureRecognizer.numberOfTouchesRequired:i
        UISwipeGestureRecognizer.direction:i""",
    ("uikit", "UIPinchGestureRecognizer"): GESTURE_KEYS,
    ("uikit", "UIRotationGestureRecognizer"): GESTURE_KEYS,
    ("uikit", "UITapGestureRecognizer"):
        "UIGestureRecognizer.disabled:b "
        "UIGestureRecognizer.cancelsTouchesInView:b "
        "UIGestureRecognizer.delaysTouchesBegan:b "
        "UIGestureRecognizer.delaysTouchesEnded:b "
        "UIGestureRecognizer.allowedTouchTypes:i "
        "UIGestureRecognizer.requiresExclusiveTouchType:b "
        "UITapGestureRecognizer._imp:r",
    ("uikit", "UITapRecognizer"):
        "UITapRecognizer.numberOfTapsRequired:i "
        "UITapRecognizer.numberOfTouchesRequired:i",
    ("uikit", "UIStoryboardShowSegueTemplate"):
        "UIIdentifier:r UISegueClassName:r "
        "UIDestinationViewControllerIdentifier:r "
        "UICustomPrepareForChildViewControllersSegueName:r UIActionName:r",
    ("uikit", "UIStoryboardPresentationSegueTemplate"):
        "UIIdentifier:r UISegueClassName:r "
        "UIDestinationViewControllerIdentifier:r "
        "UICustomPrepareForChildViewControllersSegueName:r "
        "UIModalPresentationStyle:i UIModalTransitionStyle:i",
    # The generated items of the children, and controllers with a title.
    ("uikit", "UITabBarItem"):
        "UISystemItem:i UIEnabled:b UITag:i UITitle:r UISpringLoaded:b "
        "UIBadgeValue:r UIBadgeColor:r UIImage:r UISelectedTemplateImage:r",
    ("uikit", "UIBarButtonItem"):
        "UICustomView:r UIEnabled:b UIIsSystemItem:b UISystemItem:i "
        "UIStyle:i UIHidesSharedBG:b UITag:i UITitle:r UIWidth:f "
        "UIImage:r UILandscapeImagePhone:r",
    ("uikit", "UINavigationItem"):
        "UITitle:r UIAttributedTitle:r UIPrompt:r UIBackBarButtonItem:r "
        "UILeftItemsSupplementBackButton:b UILeftBarButtonItem:r "
        "UIRightBarButtonItem:r UILeftBarButtonItems:r "
        "UITitleView:r UICenterItemGroups:r UIRightBarButtonItems:r "
        "UILargeTitleDisplayMode:i UINavigationBar:r",
    # The order of the keys of a view.
    ("uikit", "UINavigationBar"):
        "UIBounds:D UICenter:D UIBackgroundColor:r UIDeepDrawRect:b "
        "UIOpaque:b UIHidden:b UITag:i UIUserInteractionDisabled:b "
        "UIAutoresizeSubviews:b UIAutoresizingMask:i UIAlpha:f "
        "UIClipsToBounds:b UITintColor:r UIViewContentHuggingPriority:r",
    ("uikit", "UITabBar"): "UIBarTranslucence:i UIBarStyle:i",
    # The keys of a view controller come before those of the player and the
    # page controller.
    ("uikit", "AVPlayerViewController"):
        "UITitle:r UITabBarItem:r UINavigationItem:r UIStoryboardIdentifier:r "
        "UIRestorationIdentifier:r UIParentViewController:r "
        "UIStoryboardSegueTemplates:r "
        "UIKeyAutomaticallyAdjustsScrollViewInsets:i AVShowsPlaybackControls:b",
    ("uikit", "UIPageViewController"):
        "UITitle:r UITabBarItem:r UINavigationItem:r UIStoryboardIdentifier:r "
        "UIRestorationIdentifier:r UIParentViewController:r "
        "UIStoryboardSegueTemplates:r UIAutoresizesArchivedViewToFullSize:b "
        "UIKeyAutomaticallyAdjustsScrollViewInsets:i",
    ("uikit", "UISplitViewController"):
        "UITitle:r UITabBarItem:r UIStoryboardIdentifier:r "
        "UIRestorationIdentifier:r UIParentViewController:r "
        "UIChildViewControllers:r UIStoryboardSegueTemplates:r "
        "UIKeyAutomaticallyAdjustsScrollViewInsets:i "
        "UISplitViewControllerPrimaryEdge:i",
    ("uikit", "UIToolbar"):
        "UIBounds:D UICenter:D UIBackgroundColor:r UIDeepDrawRect:b "
        "UIOpaque:b UIHidden:b UITag:i UIUserInteractionDisabled:b "
        "UIAutoresizeSubviews:b UIAutoresizingMask:i UIAlpha:f "
        "UIClearsContextBeforeDrawing:b UITintColor:r "
        "UIViewContentHuggingPriority:r UIViewSemanticContentAttribute:i "
        "UIViewLargeContentStoredProperties:r UIBarStyle:i "
        "UIBarTintColor:r UIItems:r UIBarPosition:i UIBarTranslucence:i",
    ("uikit", "UIViewController"):
        "UITitle:r UITabBarItem:r UINavigationItem:r UIParentViewController:r "
        "UIToolbarItems:r UIStoryboardSegueTemplates:r",
    ("uikit", "UINavigationController"):
        "UITitle:r UITabBarItem:r UINavigationItem:r UIParentViewController:r "
        "UIToolbarItems:r UIChildViewControllers:r UIStoryboardSegueTemplates:r "
        "UITopLevelObjectsToKeepAliveFromStoryboard:r",
    ("uikit", "UITabBarController"):
        "UITitle:r UIChildViewControllers:r "
        "UITopLevelObjectsToKeepAliveFromStoryboard:r",
}

# Classes that UIKit writes like the one that they are made from, such as the
# built-in labels of table view cells. They get its keys and order too, since
# the outputs do not have every key of them.
SAME_KEYS = {
    ("uikit", "UITableViewLabel"): ("uikit", "UILabel"),
}

# The keys with the class names of a class swapper come first in AppKit and last
# in UIKit. Every rule gets them, since a swapper follows the rule of the class
# that it stands for.
SWAPPED = {
    "appkit": ("NSClassName", "NSOriginalClassName"),
    "uikit": ("UIClassName", "UIOriginalClassName"),
}

# Lists and dictionaries have no rules.
LISTS = {
    "NSArray", "NSDictionary", "NSMutableArray", "NSMutableDictionary",
    "NSMutableSet", "NSOrderedSet", "NSSet",
}

# The letters of the value types; nil is a reference.
TYPES = {0: "i", 1: "i", 2: "i", 3: "i", 4: "b", 5: "b", 6: "f", 7: "d",
         8: "D", 9: "r", 10: "r"}

SIZES = {0: 1, 1: 2, 2: 4, 3: 8, 4: 0, 5: 0, 6: 4, 7: 8, 9: 0, 10: 4}

PLATFORMS = {"appkit": "AppKit", "uikit": "UIKit"}


class Archive:
    """The parts of a NIB archive that the rules come from."""

    def __init__(self, data, path):
        self.path = path
        _, _, objects, objectsAt, keys, keysAt, values, valuesAt, classes, \
            classesAt = struct.unpack_from("<10I", data, 10)

        def number(at):
            result = shift = 0
            while True:
                byte = data[at]
                at += 1
                result |= (byte & 0x7f) << shift
                shift += 7
                if byte & 0x80:
                    return result, at

        at = classesAt
        self.classes = []
        for _ in range(classes):
            size, at = number(at)
            count, at = number(at)
            fallbacks = struct.unpack_from("<%dI" % count, data, at)
            at += 4 * count
            name = data[at:at + size].rstrip(b"\0").decode()
            self.classes.append((name, fallbacks))
            at += size
        self.platform = "uikit" if data[at:] else "appkit"

        at = keysAt
        names = []
        for _ in range(keys):
            size, at = number(at)
            names.append(data[at:at + size].decode())
            at += size

        # (key, type, object index or the data of a DATA value)
        allValues = []
        at = valuesAt
        for _ in range(values):
            key, at = number(at)
            kind = data[at]
            at += 1
            payload = None
            if kind == 8:
                size, at = number(at)
                payload = data[at:at + size]
                at += size
            else:
                if kind == 10:
                    payload = struct.unpack_from("<I", data, at)[0]
                at += SIZES[kind]
            allValues.append((names[key], kind, payload))

        at = objectsAt
        self.names = []
        self.items = []
        for _ in range(objects):
            index, at = number(at)
            first, at = number(at)
            count, at = number(at)
            self.names.append(self.classes[index][0])
            self.items.append(allValues[first:first + count])

    def effectiveClass(self, index):
        """The class whose rules an object follows."""
        if self.names[index] in SWAPPERS:
            for key, _, value in self.items[index]:
                if key in ("NSOriginalClassName", "UIOriginalClassName"):
                    return self.items[value][0][2].decode()
        return self.names[index]


def getTarget(path):
    """The system that a NIB was compiled for, as far as the rules care."""
    match = re.search(r"targets/(\d+)-([\w.]+)/", path)
    if match:
        return match.group(2)
    match = re.search(r"options/out/.*-(\d+\.\d+)/", path)
    return match.group(1) if match else "ref"


def getRuntime(path):
    name = os.path.basename(path)
    match = re.match(r"keyedobjects-(\d+)\.nib", name)
    if match:
        version = int(match.group(1))
        return "%d.%d" % (version // 10000, version // 100 % 100)
    match = re.match(r"objects-([\d.]+)\+\.nib", name)
    return match.group(1) if match else getTarget(path)


# The folders of the reference directory with NIBs; all must be there.
PARTS = ("pass1", "pass2", "pass3", "pass4", "targets", "options/out",
         "options/xib-menu/out")


def failWalk(error):
    raise error


def readArchives(top):
    """All archives below 'top', embedded ones too, with their runtimes."""
    for part in PARTS:
        folder = os.path.join(top, part)
        if not os.path.isdir(folder):
            sys.exit("make-class-rules.py: no directory " + folder)
        for directory, folders, names in os.walk(folder, onerror=failWalk):
            folders.sort()
            for name in sorted(names):
                path = os.path.join(directory, name)
                if not name.endswith(".nib") or os.path.islink(path):
                    continue
                with open(path, "rb") as f:
                    data = f.read()
                runtime = getRuntime(path[len(top):])
                pending = [data] if data.startswith(b"NIBArchive") else []
                while pending:
                    archive = Archive(pending.pop(), path)
                    for items in archive.items:
                        pending.extend(v for _, kind, v in items
                                       if kind == 8 and
                                       v.startswith(b"NIBArchive"))
                    yield archive, runtime


def collect(top):
    """What the archives say about the rules of each (platform, rule)."""
    order = collections.defaultdict(
        lambda: collections.defaultdict(set))  # key: the keys in front of it
    types = collections.defaultdict(set)
    fallbacks = collections.defaultdict(set)
    count = 0

    for archive, runtime in readArchives(top):
        count += 1
        for name, indices in archive.classes:
            fallbacks[archive.platform, name].add(
                ",".join(archive.classes[i][0] for i in indices) or "-")
        for index, items in enumerate(archive.items):
            if archive.names[index] in LISTS:
                continue
            name = archive.effectiveClass(index)
            if name in OLD and runtime.startswith("10."):
                name += "@10"
            rule = archive.platform, name
            if archive.names[index] in SWAPPERS:
                items = [x for x in items
                         if x[0] not in SWAPPED[archive.platform]]
            order[rule]
            for key, kind, _ in items:
                order[rule][key]
                types[rule, key].add(TYPES[kind])
            for previous, following in zip(items, items[1:]):
                order[rule][following[0]].add(previous[0])

    for rule, words in MEASURED.items():
        for chain in words.split("|"):
            previous = None
            for word in chain.split():
                key, kind = word.split(":")
                order[rule][key]
                types[rule, key].add(kind)
                if previous:
                    order[rule][key].add(previous)
                previous = key

    for rule, base in SAME_KEYS.items():
        for key, before in order[base].items():
            order[rule][key].update(before)
            types[rule, key].update(types[base, key])

    return order, types, fallbacks, count


def makeRules(order, types, fallbacks):
    """{platform: [rule line]}, the number of keys and the problems."""
    problems = []
    keyCount = 0
    rules = collections.defaultdict(list)

    for (platform, name), found in sorted(fallbacks.items()):
        if found != {FALLBACK.get(name, "-")}:
            problems.append("fallback of %s: %s" % (name, sorted(found)))

    for (platform, name), graph in sorted(order.items()):
        if name in SWAPPERS:
            continue
        sorter = graphlib.TopologicalSorter(
            {key: sorted(before) for key, before in sorted(graph.items())})
        try:
            keys = list(sorter.static_order())
        except graphlib.CycleError as error:
            problems.append("no single order of %s: %s" % (name, error.args[1]))
            continue

        words = []
        for key in keys:
            found = types[(platform, name), key]
            if len(found) > 1:
                problems.append("types of %s %s: %s" %
                                (name, key, sorted(found)))
            if not re.fullmatch(r"[!#-\[\]-~]+", key) or ":" in key:
                problems.append("key of %s: %r" % (name, key))
            conditional = ((platform == "appkit" and key in CONDITIONAL) or
                           (name, key) in CONDITIONAL_OF)
            words.append(key + ":" + "".join(sorted(found)) +
                         ("~" if conditional else ""))

        # NSCustomObject, NSCustomResource and NSCustomView have a key
        # "NSClassName" of their own, which keeps its place. No archive swaps
        # one of them.
        swapped = [key + ":r" for key in SWAPPED[platform] if key not in keys]
        words = swapped + words if platform == "appkit" else words + swapped
        keyCount += len(keys)
        rules[platform].append("\t".join(
            (name, FALLBACK.get(name.split("@")[0], "-"),
             "number" if name == "NSNumber" else
             "shared" if name in SHARED else "-", " ".join(words))))

    return rules, keyCount, problems


def quote(text):
    return '"%s"' % text.replace("\t", "\\t")


def wrap(rule):
    """The rule as adjacent string literals of at most 80 columns."""
    lines = []
    line = ""
    for piece in re.findall(r"[^ \t]*[ \t]|[^ \t]+$", rule):
        if line and len(quote(line + piece)) > 74:
            lines.append(line)
            line = ""
        line += piece
    lines.append(line)
    return "\n".join("    " + quote(x) for x in lines) + ","


def makeSource(platform, rules):
    name = PLATFORMS[platform] + "ClassRules"
    text = ["""\
// The class rules of %s for common/formats/resources/object-graph.h.
// Generated by ibtool/tools/make-class-rules.py from Apple's outputs.
// Do not edit.
//
// SPDX-License-Identifier: GPL-2.0-only

#include <cstddef>

namespace nib {

extern const char *const %s[];
extern const size_t %sCount;

const char *const %s[] = {
""" % (PLATFORMS[platform], name, name[:-1], name)]
    text += [wrap(rule) + "\n" for rule in rules]
    text.append("""\
};

const size_t %sCount =
    sizeof(%s) / sizeof(*%s);

} // namespace nib
""" % (name[:-1], name, name))
    return "".join(text)


def writeFiles(output, sources):
    """Writes all files or none: each is complete before one is replaced."""
    written = []
    try:
        for name, text in sources:
            path = os.path.join(output, name)
            written.append((path + ".tmp", path))
            with open(path + ".tmp", "w", newline="\n") as f:
                f.write(text)
        for temporary, path in written:
            os.replace(temporary, path)
    finally:
        for temporary, _ in written:
            if os.path.exists(temporary):
                os.remove(temporary)


def main():
    if len(sys.argv) != 3:
        sys.exit("usage: make-class-rules.py <reference directory> "
                 "<output directory>")
    top, output = sys.argv[1].rstrip("/") + "/", sys.argv[2]

    order, types, fallbacks, count = collect(top)
    rules, keyCount, problems = makeRules(order, types, fallbacks)
    # An empty table would not compile.
    problems += ["no rules of %s" % PLATFORMS[platform]
                 for platform in sorted(PLATFORMS) if not rules[platform]]

    for problem in problems:
        print(problem, file=sys.stderr)
    print("%d archives, %d rules, %d keys, %d problems" %
          (count, sum(map(len, rules.values())), keyCount, len(problems)),
          file=sys.stderr)
    if problems:
        sys.exit(1)

    writeFiles(output, [("class-rules-%s.cpp" % platform,
                         makeSource(platform, rules[platform]))
                        for platform in sorted(PLATFORMS)])


if __name__ == "__main__":
    main()
