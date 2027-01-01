/***********************************************************************
 *  OSXCross tools                                                     *
 *  Copyright (C) 2027 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see ibtool/COPYING.                         *
 ***********************************************************************/

#include "uikit/segues.h"

#include <set>

#include "document/reader.h"
#include "nib/custom-class.h"
#include "target/class-names.h"
#include "uikit/cell-archives.h"
#include "uikit/controllers.h"

namespace uikit {

namespace {

const struct {
  const char *kind, *className, *action; // 'action' is null without one
} Kinds[] = {
    {"show", "UIStoryboardShowSegueTemplate", "showViewController:sender:"},
    {"showDetail", "UIStoryboardShowSegueTemplate",
     "showDetailViewController:sender:"},
    {"presentation", "UIStoryboardPresentationSegueTemplate", nullptr},
    {"popoverPresentation", "UIStoryboardPopoverPresentationSegueTemplate",
     nullptr},
    {"embed", "UIStoryboardEmbedSegueTemplate", nullptr},
    {"unwind", "UIStoryboardUnwindSegueTemplate", nullptr},
};

const document::Choice PresentationStyles[] = {
    {"automatic", -2}, {"fullScreen", 0},         {"none", 0},
    {"pageSheet", 1},  {"formSheet", 2},          {"currentContext", 3},
    {"custom", 4},     {"overFullScreen", 5},     {"overCurrentContext", 6},
    {"popover", 7},    {"blurOverFullScreen", 8}, {nullptr, 0}};

const document::Choice TransitionStyles[] = {{"coverVertical", 0},
                                             {"flipHorizontal", 1},
                                             {"crossDissolve", 2},
                                             {"partialCurl", 3},
                                             {nullptr, 0}};

std::string getAttribute(const document::Node &node, const char *name) {
  const std::string *value = document::findValue(node, name);
  return value ? *value : std::string();
}

// Apple's ibtool drops the segues of the recognizers that report more than
// once: pan, screen edge pan, pinch, rotation and long press.
bool canTrigger(const std::string &element) {
  return element == "button" || element == "barButtonItem" ||
         element == "tapGestureRecognizer" ||
         element == "swipeGestureRecognizer";
}

// Whether the element is in the title view of a navigation item or in the
// custom view of a button of a bar, or is that view.
bool isInBar(const document::Node &element) {
  for (const document::Node *at = &element; at; at = at->getParent())
    if (at->getKey() == "titleView" || at->getKey() == "customView")
      return true;
  return false;
}

// A popover was only measured at the button that triggers it.
bool isAnchored(const document::Node &segue) {
  const document::Node &source = *segue.getParent()->getParent();
  return source.getName() == "barButtonItem" &&
         getAttribute(segue, "popoverAnchorBarButtonItem") == source.getID();
}

// Whether the anchor of a popover of a controller is one of its bar buttons.
bool hasBarButtonAnchor(const document::Node &segue,
                        const document::Node &controller,
                        const document::Document &document) {
  const document::Node *anchor =
      document.find(getAttribute(segue, "popoverAnchorBarButtonItem"));
  if (!anchor || anchor->getName() != "barButtonItem")
    return false;
  while (anchor && anchor != &controller)
    anchor = anchor->getParent();
  return anchor;
}

// The arrows of a popover, as UIPopoverArrowDirection has them.
int64_t readArrows(document::Reader &reader, document::Problems &problems) {
  const document::Node *node =
      reader.child("popoverArrowDirection", "popoverArrowDirection");
  if (!node)
    return 0;
  document::Reader arrows(*node, problems);
  const char *const names[] = {"up", "down", "left", "right"};
  int64_t bits = 0;
  for (int i = 0; i < 4; ++i)
    if (arrows.flag(names[i], false))
      bits |= 1 << i;
  return bits;
}

// What an element that has a segue cannot have: it is a second action without
// an event type for a recognizer, of which Apple's ibtool keeps one.
bool hasOtherAction(const document::Node &source) {
  const document::Node *list = document::findChild(source, "connections", "");
  if (list)
    for (const document::Node *child : list->getChildren())
      if (child->getName() == "action" &&
          (source.getName() != "button" ||
           getAttribute(*child, "eventType").empty()))
        return true;
  return false;
}

} // unnamed namespace

const char *getSegueClass(const document::Node &segue) {
  const std::string kind = getAttribute(segue, "kind");
  for (const auto &entry : Kinds)
    if (kind == entry.kind)
      return entry.className;
  return nullptr;
}

int64_t getTriggerEvents(const document::Node &source) {
  // Touch up inside.
  return source.getName() == "button" ? 64 : 0;
}

std::string getCreatedName(const document::Node &controller) {
  return "createdBySelector " + controller.getID();
}

std::string getSegueTemplatesName(const document::Node &controller) {
  return "segueTemplates " + controller.getID();
}

void checkSegues(const Storyboard &storyboard,
                 const document::Document &document,
                 document::Problems &problems) {
  // A cell can have one segue for its selection and one for its accessory.
  std::set<std::pair<const document::Node *, std::string>> triggers;
  for (const Segue &segue : storyboard.segues) {
    const document::Node &source = *segue.source;
    const std::string what = document::describe(*segue.node);
    // checkRelationships() has those.
    if (segue.relationship)
      continue;
    if (!getSegueClass(*segue.node)) {
      problems.add(*segue.node, what + " of this kind is not supported.");
      continue;
    }
    // A reference gets no list of templates, which a segue of it would need.
    if (source.getName() == "viewControllerPlaceholder") {
      problems.add(*segue.node,
                   what + " of a storyboard reference is not supported.");
      continue;
    }
    // The <containerView> triggers its embed segue and no other one.
    const bool container = source.getName() == "containerView";
    if (container != (getAttribute(*segue.node, "kind") == "embed")) {
      problems.add(*segue.node, what + " of a <" + source.getName() +
                                    "> is not supported.");
      continue;
    }
    if (container) {
      const size_t controller = storyboard.scenes[segue.scene].controller;
      if (controller != NoController &&
          segue.destination == storyboard.controllers[controller].node)
        problems.add(*segue.node, what + " of a view controller into itself "
                                         "is not supported.");
      else if (!triggers.insert({&source, ""}).second)
        problems.add(*segue.node, what + " is a second segue of one element, "
                                         "which is not supported.");
      continue;
    }
    if (getControllerClass(source.getName())) {
      // Apple's ibtool fails with such a segue.
      if (segue.destination == &source)
        problems.add(*segue.node, what + " of a view controller to itself is "
                                         "not supported.");
      // Apple's ibtool fails without an anchor, and one in another NIB or of
      // another class was not measured.
      else if (getAttribute(*segue.node, "kind") == "popoverPresentation" &&
               !hasBarButtonAnchor(*segue.node, source, document))
        problems.add(*segue.node, what + " without a bar button of its view "
                                         "controller as the anchor is not "
                                         "supported.");
      continue;
    }
    const bool cell = isCell(source);
    const std::string trigger =
        cell ? getAttribute(*segue.node, "trigger") : std::string();
    if (getAttribute(*segue.node, "kind") == "popoverPresentation" &&
        !isAnchored(*segue.node))
      problems.add(*segue.node, what + " without its bar button as the anchor "
                                       "is not supported.");
    else if (isInBar(source))
      problems.add(*segue.node,
                   what + " of a view in a bar is not supported.");
    else if (!trigger.empty() && (trigger != "accessoryAction" ||
                                  source.getName() != "tableViewCell"))
      problems.add(*segue.node,
                   what + " with this trigger is not supported.");
    else if (!cell && !canTrigger(source.getName()))
      problems.add(*segue.node,
                   what + " of a <" + source.getName() + "> is not supported.");
    else if (!triggers.insert({&source, trigger}).second)
      problems.add(*segue.node, what + " is a second segue of one element, "
                                       "which is not supported.");
    else if (hasOtherAction(source))
      problems.add(*segue.node,
                   what + " beside an action of the same element is not "
                          "supported.");
  }
}

resources::Object *makeSegueTemplate(const document::Node &segue,
                                     resources::Object *destination,
                                     nib::Builder &builder) {
  const nib::Pass &pass = builder.getPass();
  resources::Graph &graph = builder.getGraph();
  // The list of the controller has no other reader if it only has segues.
  document::Reader source(*segue.getParent()->getParent(), pass.problems);
  if (const document::Node *list = source.child("connections", ""))
    document::Reader(*list, pass.problems);
  document::Reader reader(segue, pass.problems);
  if (!reader.requireID())
    return nullptr;
  reader.text("kind", "");
  reader.reference("destination");
  // Which outlet of the cell gets the template.
  if (isCell(*segue.getParent()->getParent()))
    reader.text("trigger", "");

  const char *className = getSegueClass(segue);
  const char *action = nullptr;
  const std::string kind = getAttribute(segue, "kind");
  for (const auto &entry : Kinds)
    if (kind == entry.kind)
      action = entry.action;
  resources::Object *object = graph.make(className, className);

  // Also an empty one is written.
  if (reader.has("identifier"))
    object->setObject("UIIdentifier",
                      graph.text("NSString", reader.text("identifier", "")));
  const bool popover = kind == "popoverPresentation";
  // Apple's ibtool drops the custom class of an embed segue. That of a popover
  // was not measured.
  if (kind != "embed" && !popover &&
      (reader.has("customClass") || reader.has("customModule") ||
       reader.has("customModuleProvider"))) {
    const nib::ClassAttributes attributes = nib::readClass(reader);
    if (attributes.name.empty())
      reader.refuseElement("needs the name of its custom class");
    object->setObject(
        "UISegueClassName",
        graph.text("NSString", target::getCustomClass(
                                   attributes.name, attributes.module,
                                   attributes.targetProvider, pass.target)
                                   .name));
  }
  // An unwind segue has no destination, but the action that is looked for.
  object->setObject("UIDestinationViewControllerIdentifier", destination);
  if (kind == "unwind") {
    const std::string unwind = reader.text("unwindAction", "");
    if (unwind.empty())
      reader.refuseElement("needs an action to unwind to");
    object->setObject("UIAction", graph.text("NSString", unwind));
    return object;
  }
  if (kind == "embed")
    object->setBoolean("UIPerformOnViewLoad", true);
  // Also an empty one is written.
  if (reader.has("destinationCreationSelector"))
    object->setObject(
        "UICustomPrepareForChildViewControllersSegueName",
        graph.text("NSString", reader.text("destinationCreationSelector", "")));
  if (kind == "embed") {
    object->setObject("UIContainerView", nullptr);
    return object;
  }
  if (popover) {
    reader.reference("popoverAnchorBarButtonItem");
    // It changes nothing.
    if (reader.has("modalPresentationStyle"))
      reader.expect("modalPresentationStyle", "popover");
    object->setInteger("UIPermittedArrowDirections",
                       readArrows(reader, pass.problems));
    object->setObject("UIPassthroughViews", nullptr);
    object->setObject("UIAnchorBarButtonItem", nullptr);
    object->setObject("UIAnchorView", nullptr);
    return object;
  }
  if (action) {
    object->setObject("UIActionName", graph.text("NSString", action));
    return object;
  }
  if (reader.has("modalPresentationStyle")) {
    int64_t style =
        reader.choice("modalPresentationStyle", PresentationStyles, 0);
    // The automatic style is the full screen before iOS 13.
    if (style == -2 && pass.target.runtime < target::Version(13, 0))
      style = 0;
    object->setInteger("UIModalPresentationStyle", style);
  }
  if (reader.has("modalTransitionStyle"))
    object->setInteger(
        "UIModalTransitionStyle",
        reader.choice("modalTransitionStyle", TransitionStyles, 0));
  return object;
}

} // namespace uikit
