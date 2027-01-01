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

#include "uikit/controllers.h"

#include "nib/custom-class.h"
#include "nib/localized-text.h"
#include "target/class-names.h"
#include "uikit/bar-items.h"
#include "uikit/containers.h"
#include "uikit/layout.h"
#include "uikit/segues.h"

namespace uikit {

namespace {

const struct {
  const char *element, *className;
} Controllers[] = {
    {"avPlayerViewController", "AVPlayerViewController"},
    {"collectionViewController", "UICollectionViewController"},
    {"hostingController", "UIHostingController"},
    {"navigationController", "UINavigationController"},
    {"pageViewController", "UIPageViewController"},
    {"splitViewController", "UISplitViewController"},
    {"tabBarController", "UITabBarController"},
    {"tableViewController", "UITableViewController"},
    {"viewController", "UIViewController"},
    {"viewControllerPlaceholder", "UIViewController"},
};

// The element of the view of a controller.
const char *getViewElement(const document::Node &controller) {
  if (controller.getName() == "tableViewController")
    return "tableView";
  return controller.getName() == "collectionViewController" ? "collectionView"
                                                            : "view";
}

// What only table and collection view controllers have, and was only measured
// for them.
void setListValues(document::Reader &reader, resources::Object &object) {
  if (reader.flag("definesPresentationContext", false))
    object.setBoolean("UIDefinesPresentationContext", true);
  if (!reader.flag("clearsSelectionOnViewWillAppear", true))
    object.setBoolean("UIClearsSelectionOnViewWillAppear", false);
  if (!reader.flag("autoresizesArchivedViewToFullSize", true))
    object.setBoolean("UIAutoresizesArchivedViewToFullSize", false);
}

// The top and the bottom layout guide, which only a document without safe
// areas has.
void readLayoutGuides(document::Reader &controller,
                      const document::Head &head,
                      document::Problems &problems) {
  const document::Node *list = controller.child("layoutGuides", "");
  // Without safe areas, the view has the guides also if the list is missing.
  if (!list)
    return;
  if (head.safeAreas) {
    controller.refuseElement("cannot have layout guides if the document uses "
                             "safe areas");
    return;
  }
  document::Reader all(*list, problems);
  const std::vector<const document::Node *> &guides = list->getChildren();
  const char *const types[] = {"top", "bottom"};
  if (guides.size() != 2 ||
      guides[0]->getName() != "viewControllerLayoutGuide" ||
      guides[1]->getName() != "viewControllerLayoutGuide") {
    all.refuseElement("has to have the top and the bottom guide");
    return;
  }
  for (size_t i = 0; i < 2; ++i) {
    document::Reader guide(*guides[i], problems);
    guide.expect("type", types[i]);
    guide.requireID();
  }
}

// The bits of the edges of <extendedEdge>. All four are the usual ones.
void setExtendedLayout(document::Reader &reader, resources::Object &object,
                       nib::Builder &builder) {
  if (const document::Node *node =
          reader.child("extendedEdge", "edgesForExtendedLayout")) {
    document::Reader edges(*node, builder.getPass().problems);
    const char *const names[] = {"top", "left", "bottom", "right"};
    int64_t bits = 0;
    for (int i = 0; i < 4; ++i)
      if (edges.flag(names[i], false))
        bits |= 1 << i;
    if (bits != 15)
      object.setInteger("UIKeyEdgesForExtendedLayout", bits);
  }
  if (reader.flag("extendedLayoutIncludesOpaqueBars", false))
    object.setInteger("UIKeyExtendedLayoutIncludesOpaqueBars", 1);
  if (reader.flag("hidesBottomBarWhenPushed", false))
    object.setBoolean("UIHidesBottomBarWhenPushed", true);
}

// The styles of a controller. The automatic one and "none" write nothing, and
// neither does "coverVertical".
const document::Choice PresentationStyles[] = {
    {"automatic", -2},    {"none", -2},           {"fullScreen", 0},
    {"pageSheet", 1},     {"formSheet", 2},       {"currentContext", 3},
    {"overFullScreen", 5}, {"overCurrentContext", 6}, {"popover", 7},
    {nullptr, 0}};

const document::Choice TransitionStyles[] = {{"coverVertical", 0},
                                             {"flipHorizontal", 1},
                                             {"crossDissolve", 2},
                                             {"partialCurl", 3},
                                             {nullptr, 0}};

void setPresentation(document::Reader &reader, resources::Object &object) {
  if (reader.has("modalTransitionStyle")) {
    const int64_t style =
        reader.choice("modalTransitionStyle", TransitionStyles, 0);
    if (style)
      object.setInteger("UIModalTransitionStyle", style);
  }
  if (reader.has("modalPresentationStyle")) {
    const int64_t style =
        reader.choice("modalPresentationStyle", PresentationStyles, -2);
    if (style != -2)
      object.setInteger("UIModalPresentationStyle", style);
  }
}

// The storyboard identifier, and the restoration identifier, which can be the
// same.
void setIdentifiers(document::Reader &reader, resources::Object &object,
                    resources::Graph &graph) {
  const std::string identifier = reader.text("storyboardIdentifier", "");
  const bool use =
      reader.flag("useStoryboardIdentifierAsRestorationIdentifier", false);
  const std::string restoration = reader.text("restorationIdentifier", "");
  resources::Object *own = nullptr;
  if (!identifier.empty()) {
    own = graph.text("NSString", identifier);
    object.setObject("UIStoryboardIdentifier", own);
  }
  // Which of the two Apple's ibtool takes was not measured.
  if (use && !restoration.empty())
    reader.refuse("restorationIdentifier");
  if (use && own)
    object.setObject("UIRestorationIdentifier", own);
  else if (!restoration.empty())
    object.setObject("UIRestorationIdentifier",
                     graph.text("NSString", restoration));
}

// A controller that no code has to tell from others is of the class of UIKit:
// one without a custom class and without a storyboard identifier that is not
// the initial one and that no selector creates.
bool isPlain(const document::Node &node, nib::Builder &builder) {
  const document::Node &root = builder.getPass().document.getRoot();
  const std::string *initial =
      document::findValue(root, "initialViewController");
  for (const char *attribute : {"customClass", "customModule",
                                "customModuleProvider"})
    if (document::findValue(node, attribute))
      return false;
  // An empty storyboard identifier is none.
  const std::string *identifier =
      document::findValue(node, "storyboardIdentifier");
  if (identifier && !identifier->empty())
    return false;
  if (builder.getNamed(getCreatedName(node)))
    return false;
  return !initial || *initial != node.getID();
}

} // unnamed namespace

bool hasViewElement(const std::string &element) {
  return element == "viewController" || element == "tableViewController" ||
         element == "collectionViewController";
}

const char *getControllerClass(const std::string &element) {
  for (const auto &entry : Controllers)
    if (element == entry.element)
      return entry.className;
  return nullptr;
}

void checkController(const document::Node &node, const document::Head &head,
                     document::Problems &problems) {
  document::Reader reader(node, problems);
  reader.expect("sceneMemberID", "viewController");
  if (node.getID().empty())
    reader.refuseElement("without an id is not supported");
  // A navigation or tab bar controller has no layout guides, and a table or
  // collection view controller has none either.
  if (node.getName() == "viewController")
    readLayoutGuides(reader, head, problems);
  readSimulatedBars(reader, problems);
  // sizeControllerView() gives the view this size.
  reader.child("size", "freeformSize");
  double width = 0, height = 0;
  readFreeformSize(node, problems, width, height);
  // Where Apple's ibtool puts them for a controller was not measured.
  for (const document::Node *child : node.getChildren())
    if (child->getName() == "userDefinedRuntimeAttributes" ||
        child->getName() == "accessibility")
      problems.add(*child, "<" + child->getName() +
                               "> of a view controller is not supported.");
  for (const char *element : {"freeformSimulatedSizeMetrics", "nil"})
    if (const document::Node *metrics =
            reader.child(element, "simulatedDestinationMetrics"))
      document::Reader(*metrics, problems);
  // Navigation and tab bar controllers have their view from UIKit.
  if (!hasViewElement(node.getName()))
    return;
  // The code of a view controller can make its view. A table or collection
  // view controller without one was not measured.
  const document::Node *view = reader.child(getViewElement(node), "view");
  if (view ? view->getID().empty() : node.getName() != "viewController")
    reader.refuseElement("without a view with an id is not supported");
}

std::string getExternalObjectsName(const document::Node &controller) {
  return "externalObjects " + controller.getID();
}

std::string getKeptObjectsName(const document::Node &controller) {
  return "keptObjects " + controller.getID();
}

std::string getViewNibName(const document::Node &controller,
                           const document::Node &view) {
  return controller.getID() + "-view-" + view.getID();
}

void fillControllerReference(document::Reader &reader,
                             resources::Object &object,
                             nib::Builder &builder) {
  reader.expect("sceneMemberID", "viewController");
  // Info.plist has both.
  if (reader.text("storyboardName", "").empty())
    reader.refuseElement("needs the name of its storyboard");
  reader.text("referencedIdentifier", "");
  if (reader.requireID())
    object.setObject("UIStoryboardIdentifier",
                     builder.getGraph().text(
                         "NSString",
                         "UIViewController-" + reader.getNode().getID()));
}

resources::Object *makeController(document::Reader &reader,
                                  const nib::Element &element,
                                  nib::Builder &builder) {
  return builder.getGraph().make(isPlain(reader.getNode(), builder)
                                     ? element.className
                                     : "UIClassSwapper",
                                 element.className);
}

void fillController(document::Reader &reader, resources::Object &object,
                    nib::Builder &builder) {
  resources::Graph &graph = builder.getGraph();
  const document::Node &node = reader.getNode();
  const document::Node *view = reader.child(getViewElement(node), "view");
  if (node.getName() == "tableViewController" ||
      node.getName() == "collectionViewController")
    setListValues(reader, object);
  if (reader.has("title")) {
    resources::Object *&title = builder.getNamed(getTitleName(node));
    title = nib::makeLocalizedText(builder, node, "title",
                                   reader.text("title", ""));
    object.setObject("UITitle", title);
  }
  if (!reader.flag("automaticallyAdjustsScrollViewInsets", true))
    object.setInteger("UIKeyAutomaticallyAdjustsScrollViewInsets", 0);
  if (view) {
    resources::Object *table =
        builder.getNamed(getExternalObjectsName(node));
    object.setObject("UIExternalObjectsTableForViewLoading", table);
    object.setObject(
        "UINibName",
        graph.text("NSString", getViewNibName(reader.getNode(), *view)));
  }
  if (resources::Object *kept =
          builder.getNamed(getKeptObjectsName(reader.getNode())))
    object.setObject("UITopLevelObjectsToKeepAliveFromStoryboard", kept);
  if (resources::Object *templates =
          builder.getNamed(getSegueTemplatesName(reader.getNode())))
    object.setObject("UIStoryboardSegueTemplates", templates);
  // Of the other controllers, these were not measured.
  if (reader.getNode().getName() == "viewController") {
    setExtendedLayout(reader, object, builder);
    setPresentation(reader, object);
  }
  readItems(reader, object, builder);
  setIdentifiers(reader, object, graph);
  if (isPlain(reader.getNode(), builder))
    return;

  // A hosting controller is written as a plain view controller.
  const std::string &element = reader.getNode().getName();
  resources::Object *original = graph.text(
      "NSString", element == "hostingController" ? "UIViewController"
                                                 : getControllerClass(element));
  resources::Object *className = original;
  if (reader.has("customClass") || reader.has("customModule") ||
      reader.has("customModuleProvider")) {
    const nib::ClassAttributes attributes = nib::readClass(reader);
    if (attributes.name.empty())
      reader.refuseElement("needs the name of its custom class");
    className = graph.text(
        "NSString", target::getCustomClass(attributes.name, attributes.module,
                                           attributes.targetProvider,
                                           builder.getPass().target)
                        .name);
  }
  object.setObject("UIClassName", className);
  object.setObject("UIOriginalClassName", original);
}

} // namespace uikit
