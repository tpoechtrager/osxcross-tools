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

#include "uikit/guides.h"

#include <string>

#include "uikit/constraints.h"

namespace uikit {

namespace {

const char *const SafeAreaName = "UIViewSafeAreaLayoutGuide";

void fillGuide(resources::Object &guide, resources::Object *view,
               const std::string &name, nib::Builder &builder) {
  resources::Graph &graph = builder.getGraph();
  guide.setObject("UILayoutGuideOwningView", view);
  guide.setObject("UILayoutGuideIdentifier", graph.text("NSString", name));
  guide.setBoolean("UILayoutGuideOwningViewIsLocked", view != nullptr);
  guide.setBoolean("UILayoutGuideShouldBeArchived", view != nullptr);
  guide.setBoolean("UILayoutGuideAllowsNegativeDimensions", view != nullptr);
}

// An equality of one attribute of two items.
Constraint makeEqual(resources::Object &first, resources::Object *second,
                     Attribute attribute) {
  return Constraint{&first,    attribute, second, second ? attribute : NONE,
                    /*relation=*/0, /*multiplier=*/1, /*constant=*/0,
                    /*priority=*/1000};
}

resources::Object *make(const Constraint &constraint, bool archived,
                        const char *className, nib::Builder &builder) {
  resources::Object *object =
      builder.getGraph().make(className, className);
  setConstraint(*object, constraint, archived);
  return object;
}

} // unnamed namespace

void fillSafeArea(resources::Object &guide, resources::Object &view,
                  nib::Builder &builder) {
  resources::Graph &graph = builder.getGraph();
  fillGuide(guide, &view, SafeAreaName, builder);
  resources::Object *constraints = graph.list("NSArray");
  const struct {
    const char *name;
    Attribute attribute;
    bool guideFirst;
  } sides[] = {{"-top", TOP, true},
               {"-left", LEFT, true},
               {"-bottom", BOTTOM, false},
               {"-right", RIGHT, false}};
  for (const auto &side : sides) {
    resources::Object &first = side.guideFirst ? guide : view;
    resources::Object &second = side.guideFirst ? view : guide;
    resources::Object *constraint =
        make(makeEqual(first, &second, side.attribute), false,
             "NSLayoutConstraint", builder);
    constraint->setObject(
        "NSLayoutIdentifier",
        graph.text("NSString", std::string(SafeAreaName) + side.name));
    constraints->append(constraint);
  }
  guide.setObject("UILayoutGuideSystemConstraints", constraints);
}

resources::Object *makeEmptyGuide(nib::Builder &builder) {
  resources::Object *guide =
      builder.getGraph().make("UILayoutGuide", "UILayoutGuide");
  fillGuide(*guide, nullptr, std::string(), builder);
  return guide;
}

std::vector<resources::Object *>
makeSupportGuides(resources::Object &view, resources::Object &constraints,
                  nib::Builder &builder) {
  resources::Graph &graph = builder.getGraph();
  std::vector<resources::Object *> guides;
  for (const bool top : {true, false}) {
    resources::Object *guide =
        graph.make("_UILayoutGuide", "_UILayoutGuide");
    guide->setBoolean("UIDeepDrawRect", true);
    guide->setBoolean("UIOpaque", true);
    guide->setBoolean("UIHidden", true);
    guide->setBoolean("UIAutoresizeSubviews", true);
    guide->setBoolean("UIViewDoesNotTranslateAutoresizingMaskIntoConstraints",
                      true);

    resources::Object *height = graph.list("NSMutableArray");
    // Apple gives this one the attribute of the width.
    Constraint support = makeEqual(*guide, nullptr, WIDTH);
    support.priority = 999;
    height->append(
        make(support, true, "_UILayoutSupportConstraint", builder));
    guide->setObject("UIViewAutolayoutConstraints", height);
    guide->setInteger("UIViewSemanticContentAttribute", 0);
    guide->setObject("UIViewLargeContentStoredProperties", nullptr);
    guide->setObject("_UILayoutGuideIdentifier",
                     graph.text("NSString", top ? "_UIViewControllerTop"
                                                : "_UIViewControllerBottom"));

    resources::Object *remove = graph.list("NSArray");
    std::vector<Constraint> toView;
    toView.push_back(makeEqual(*guide, &view, LEADING));
    if (top) {
      toView.push_back(makeEqual(*guide, &view, TOP));
      toView.push_back(makeEqual(*guide, nullptr, HEIGHT));
    } else {
      toView.push_back(makeEqual(*guide, nullptr, HEIGHT));
      toView.push_back(makeEqual(view, guide, BOTTOM));
    }
    for (const Constraint &constraint : toView) {
      resources::Object *object =
          make(constraint, true, "NSLayoutConstraint", builder);
      remove->append(object);
      constraints.append(object);
    }
    guide->setObject("_UILayoutGuideConstraintsToRemove", remove);
    guides.push_back(guide);
  }
  return guides;
}

} // namespace uikit
