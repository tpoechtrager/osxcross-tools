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

#include "shared/constraints.h"
#include "uikit/cells.h"
#include "uikit/views.h"

namespace uikit {

shared::Constraint makeEqual(resources::Object &first,
                             resources::Object *second,
                             shared::Attribute attribute) {
  return shared::Constraint{&first,    attribute,
                            second,    second ? attribute : shared::NONE,
                            /*relation=*/0, /*multiplier=*/1,
                            /*constant=*/0,
                            /*priority=*/1000, /*symbol=*/nullptr};
}

resources::Object *makeConstraintObject(const shared::Constraint &constraint,
                                        bool archived, const char *className,
                                        nib::Builder &builder) {
  resources::Object *object = builder.getGraph().make(className, className);
  shared::setConstraint(*object, constraint, archived);
  return object;
}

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

// The content and the frame layout guide of a scroll view. Unlike a safe area,
// they are not archived, and their constraints neither.
void fillScrollGuide(resources::Object &guide, resources::Object &view,
                     bool frame, nib::Builder &builder) {
  resources::Graph &graph = builder.getGraph();
  const std::string name = std::string("UIScrollView-") +
                           (frame ? "frameLayoutGuide" : "contentLayoutGuide");
  guide.setObject("UILayoutGuideOwningView", &view);
  guide.setObject("UILayoutGuideIdentifier", graph.text("NSString", name));
  guide.setBoolean("UILayoutGuideOwningViewIsLocked", true);
  guide.setBoolean("UILayoutGuideShouldBeArchived", false);
  guide.setBoolean("UILayoutGuideAllowsNegativeDimensions", false);
  resources::Object *constraints = graph.list("NSArray");
  const struct {
    const char *name;
    shared::Attribute attribute;
  } sides[] = {{"-minX", shared::LEFT},
               {"-minY", shared::TOP},
               {"-width", shared::WIDTH},
               {"-height", shared::HEIGHT}};
  // The content guide has no size of its own.
  for (size_t i = 0; i < (frame ? 4u : 2u); ++i) {
    resources::Object *constraint =
        makeConstraintObject(makeEqual(guide, &view, sides[i].attribute), false,
                             "NSLayoutConstraint", builder);
    constraint->setObject("NSLayoutIdentifier",
                          graph.text("NSString", name + sides[i].name));
    constraints->append(constraint);
  }
  guide.setObject("UILayoutGuideSystemConstraints", constraints);
}

} // unnamed namespace

void fillSafeArea(resources::Object &guide, resources::Object &view,
                  nib::Builder &builder) {
  resources::Graph &graph = builder.getGraph();
  fillGuide(guide, &view, SafeAreaName, builder);
  resources::Object *constraints = graph.list("NSArray");
  const struct {
    const char *name;
    shared::Attribute attribute;
    bool guideFirst;
  } sides[] = {{"-top", shared::TOP, true},
               {"-left", shared::LEFT, true},
               {"-bottom", shared::BOTTOM, false},
               {"-right", shared::RIGHT, false}};
  for (const auto &side : sides) {
    resources::Object &first = side.guideFirst ? guide : view;
    resources::Object &second = side.guideFirst ? view : guide;
    resources::Object *constraint =
        makeConstraintObject(makeEqual(first, &second, side.attribute), false,
                             "NSLayoutConstraint", builder);
    constraint->setObject(
        "NSLayoutIdentifier",
        graph.text("NSString", std::string(SafeAreaName) + side.name));
    constraints->append(constraint);
  }
  guide.setObject("UILayoutGuideSystemConstraints", constraints);
}

resources::Object *makeGuideObject(document::Reader &reader,
                                   const nib::Element &element,
                                   nib::Builder &builder) {
  if (reader.getNode().getKey() == "contentLayoutGuide")
    return builder.getGraph().make("_UIScrollViewLayoutGuide",
                                   "_UIScrollViewLayoutGuide");
  return nib::makePlain(reader, element, builder);
}

void fillLayoutGuide(document::Reader &reader, resources::Object &object,
                     nib::Builder &builder) {
  resources::Object *view = builder.getObject(
      getConstrainedView(*reader.getNode().getParent()));
  if (!view)
    return;
  const std::string &key = reader.getNode().getKey();
  if (key == "safeArea")
    fillSafeArea(object, *view, builder);
  else
    fillScrollGuide(object, *view, key == "frameLayoutGuide", builder);
}

resources::Object *makeEmptyGuide(nib::Builder &builder) {
  resources::Object *guide =
      builder.getGraph().make("UILayoutGuide", "UILayoutGuide");
  fillGuide(*guide, nullptr, std::string(), builder);
  return guide;
}

std::string getGuideName(const document::Node &guide) {
  return "layout guide " + guide.getID();
}

std::vector<resources::Object *>
makeSupportGuides(resources::Object &view,
                  std::vector<resources::Object *> &constraints,
                  nib::Builder &builder) {
  resources::Graph &graph = builder.getGraph();
  std::vector<resources::Object *> guides;
  for (const bool top : {true, false}) {
    resources::Object *guide =
        graph.make("_UILayoutGuide", "_UILayoutGuide");
    setDrawing(*guide, /*hidden=*/true);
    guide->setBoolean("UIViewDoesNotTranslateAutoresizingMaskIntoConstraints",
                      true);

    resources::Object *height = graph.list("NSMutableArray");
    // Apple gives this one the attribute of the width.
    shared::Constraint support = makeEqual(*guide, nullptr, shared::WIDTH);
    support.priority = 999;
    height->append(
        makeConstraintObject(support, true, "_UILayoutSupportConstraint",
                             builder));
    guide->setObject("UIViewAutolayoutConstraints", height);
    setClosing(*guide);
    guide->setObject("_UILayoutGuideIdentifier",
                     graph.text("NSString", top ? "_UIViewControllerTop"
                                                : "_UIViewControllerBottom"));

    resources::Object *remove = graph.list("NSArray");
    std::vector<shared::Constraint> toView;
    toView.push_back(makeEqual(*guide, &view, shared::LEADING));
    if (top) {
      toView.push_back(makeEqual(*guide, &view, shared::TOP));
      toView.push_back(makeEqual(*guide, nullptr, shared::HEIGHT));
    } else {
      toView.push_back(makeEqual(*guide, nullptr, shared::HEIGHT));
      toView.push_back(makeEqual(view, guide, shared::BOTTOM));
    }
    for (const shared::Constraint &constraint : toView) {
      resources::Object *object =
          makeConstraintObject(constraint, true, "NSLayoutConstraint", builder);
      remove->append(object);
      constraints.push_back(object);
    }
    guide->setObject("_UILayoutGuideConstraintsToRemove", remove);
    guides.push_back(guide);
  }
  return guides;
}

void nameSupportGuides(const document::Node &controller,
                       const std::vector<resources::Object *> &guides,
                       nib::Builder &builder) {
  if (const document::Node *list =
          document::findChild(controller, "layoutGuides", "")) {
    const std::vector<const document::Node *> &named = list->getChildren();
    for (size_t i = 0; i < named.size() && i < guides.size(); ++i)
      builder.getNamed(getGuideName(*named[i])) = guides[i];
  }
}

} // namespace uikit
