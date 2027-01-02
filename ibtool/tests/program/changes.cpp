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

// Every document in tests/data/ with one thing changed at a time: unknown
// attributes and elements and wrong values are refused, other valid values
// change the output. A new attribute in a document needs an entry in one of
// changes-*.cpp.

#include <cctype>
#include <functional>
#include <map>
#include <set>

#include "appkit/compile.h"
#include "appkit/elements.h"
#include "changes.h"
#include "common/base/xml/element.h"
#include "common/base/plist/plist.h"
#include "document/design-names.h"
#include "documents.h"
#include "harness/nib-query.h"
#include "test-framework/test.h"
#include "uikit/compile.h"
#include "uikit/controllers.h"

namespace {

// Ids are names: references and localized texts show them, and these changes
// would only break references. Two elements have an id that means something.
bool isIdentity(const std::string &element, const std::string &attribute) {
  return attribute == "id" && element != "application" &&
         element != "adaptation";
}

std::string escape(const std::string &text) {
  std::string result;
  for (const char c : text) {
    if (c == '&')
      result += "&amp;";
    else if (c == '<')
      result += "&lt;";
    else if (c == '"')
      result += "&quot;";
    else if (c == '\t')
      result += "&#9;";
    else
      result += c;
  }
  return result;
}

void write(const xml::Element &element, std::string &out) {
  out += "<" + element.name;
  for (const auto &attribute : element.attributes)
    out += " " + attribute.first + "=\"" + escape(attribute.second) + "\"";
  out += ">";
  if (element.name == "string" || element.name == "mutableString")
    out += escape(element.text);
  for (const xml::Element &child : element.children)
    write(child, out);
  out += "</" + element.name + ">";
}

bool isIos(const xml::Element &root) {
  for (const auto &attribute : root.attributes)
    if (attribute.first == "targetRuntime")
      return attribute.second == "iOS.CocoaTouch";
  return false;
}

// Two macOS deployment targets, and those of iOS, between which named colors
// and the files for later systems change.
std::vector<target::Version> getDeployments(bool ios) {
  if (ios)
    return {target::Version(12, 0), target::Version(17, 0)};
  return {target::Version(14, 0), target::Version(15, 0)};
}

bool isUUID(const std::string &text, size_t begin) {
  if (text.size() - begin < 36)
    return false;
  for (size_t i = 0; i < 36; ++i) {
    const char c = text[begin + i];
    if (i == 8 || i == 13 || i == 18 || i == 23 ? c != '-'
                                                : !std::isxdigit(
                                                      (unsigned char)c))
      return false;
  }
  return true;
}

// The UUIDs of a macOS storyboard come from the text of the document, so that
// every change gives others: number them instead.
void numberUUIDs(std::string &output) {
  std::map<std::string, size_t> numbers;
  for (size_t i = 0; i + 36 <= output.size(); ++i) {
    if (!isUUID(output, i))
      continue;
    const size_t number =
        numbers.emplace(output.substr(i, 36), numbers.size()).first->second;
    std::string name = "UUID" + std::to_string(number);
    name.resize(36, '.');
    output.replace(i, 36, name);
    i += 35;
  }
}

// The deployment targets of this document.
std::vector<target::Version> getDeployments(const xml::Element &root) {
  std::string text;
  write(root, text);
  if (isIos(root) && text.find(OnlyFromIos15) != std::string::npos)
    return {target::Version(15, 0), target::Version(17, 0)};
  return getDeployments(isIos(root));
}

// The names and contents of the files that the document gives for one system,
// "" if it is refused.
std::string compile(const xml::Element &root, target::Version deployment) {
  std::string text;
  write(root, text);
  document::Problems problems;
  document::Document document;
  if (!document.parse(util::toBytes(text), problems))
    return std::string();
  const bool ios = isIos(root);
  target::Target target;
  target.platform = ios ? target::IOS : target::MACOS;
  target.deployment = target.runtime = deployment;
  target.localized = true;
  nib::Result result;
  if (!(ios ? uikit::compile : appkit::compile)(document, target, result,
                                                problems))
    return std::string();
  document.reportUnread(problems);
  if (!problems.empty())
    return std::string();
  std::string output = plist::writeXML(result.info);
  for (const nib::Nib &nib : result.nibs)
    output += "\n" + nib.name + "\n" + util::toString(nib.data);
  numberUUIDs(output);
  return output;
}

// compile() for each deployment target of the document's platform.
std::vector<std::string> compileAll(const xml::Element &root) {
  std::vector<std::string> outputs;
  for (const target::Version &deployment : getDeployments(root))
    outputs.push_back(compile(root, deployment));
  return outputs;
}

// Every system refuses it.
void checkRefused(const xml::Element &root) {
  for (const std::string &output : compileAll(root))
    CHECK_EQ(output, "");
}

// Every system accepts it, and gives something else than 'original'.
void checkChanged(const xml::Element &root,
                  const std::vector<std::string> &original) {
  const std::vector<std::string> outputs = compileAll(root);
  for (size_t i = 0; i < outputs.size(); ++i) {
    CHECK(outputs[i] != "");
    CHECK(outputs[i] != original[i]);
  }
}

// Every system accepts it.
bool isAccepted(const std::vector<std::string> &outputs) {
  for (const std::string &output : outputs)
    if (output.empty())
      return false;
  return true;
}

// Calls 'check' for every element, with the name of its parent.
typedef std::function<void(xml::Element &, const std::string &)> Visitor;

void visit(xml::Element &element, const Visitor &check,
           const std::string &parent = std::string()) {
  check(element, parent);
  for (size_t i = 0; i < element.children.size(); ++i)
    visit(element.children[i], check, element.name);
}

xml::Element load(const std::string &name) {
  const std::string text = harness::readData(name);
  xml::Element root;
  xml::Error error;
  REQUIRE(xml::parse(text.data(), text.size(), xml::Settings(), root, error));
  return root;
}

// The classes of the placeholders for the First Responder and the Application
// are fixed.
bool isFixedPlaceholder(const xml::Element &element) {
  for (const auto &attribute : element.attributes)
    if ((attribute.first == "id" &&
         (attribute.second == "-1" || attribute.second == "-3")) ||
        attribute.second == "firstResponder")
      return true;
  return false;
}

// The first row of an attribute. The rows of the controls are those of macOS.
// For macOS they stand in front of the other rows with the same names; for iOS
// the rows of iOS come first if 'iosRows', and those of the controls last.
const Attribute *findRow(const std::string &element,
                         const std::string &attribute, bool ios,
                         bool iosRows) {
  std::vector<const std::vector<Attribute> *> groups = {
      &DocumentAttributes,   &MenuAttributes,      &ViewAttributes,
      &ConstraintAttributes, &StackViewAttributes, &TableAttributes};
  groups.insert(ios ? groups.end() : groups.begin(), &ControlAttributes);
  if (iosRows)
    groups.insert(groups.begin(), &IosAttributes);
  for (const std::vector<Attribute> *group : groups)
    for (const Attribute &entry : *group)
      if (element == entry.element && attribute == entry.attribute)
        return &entry;
  if (!ios)
    for (const Attribute &entry : AnyViewAttributes)
      if (attribute == entry.attribute)
        return &entry;
  return nullptr;
}

// The rows to test an attribute with. A storyboard of iOS has the row of iOS,
// except for the device, which decides the size of its views, and the row that
// the other tables have, with their invalid and other values.
std::vector<const Attribute *> findAttributes(const std::string &element,
                                              const std::string &attribute,
                                              bool ios, bool storyboard) {
  std::vector<const Attribute *> rows;
  const bool iosRows = ios && !(storyboard && element == "device");
  if (const Attribute *row = findRow(element, attribute, ios, iosRows))
    rows.push_back(row);
  if (ios && storyboard && iosRows) {
    const Attribute *other = findRow(element, attribute, ios, false);
    // RemovedIfLaidOut says for which views Removed holds.
    const bool covered = other && other->other == Removed && !rows.empty() &&
                         rows[0]->other &&
                         rows[0]->other == std::string(RemovedIfLaidOut);
    if (other && !covered && (rows.empty() || other != rows[0]))
      rows.push_back(other);
  }
  return rows;
}

bool has(const xml::Element &element, const std::string &name,
         const std::string &value) {
  for (const auto &attribute : element.attributes)
    if (attribute.first == name)
      return attribute.second == value;
  return false;
}

bool hasKey(const xml::Element &element, const char *key) {
  return has(element, "key", key);
}

xml::Element *findFirst(xml::Element &root, const std::string &name);

// The scrollers of a table scroll view, which hides or shows them itself.
std::set<const xml::Element *> findTableScrollers(xml::Element &root) {
  std::set<const xml::Element *> scrollers;
  visit(root, [&](xml::Element &element, const std::string &) {
    if (element.name != "scrollView" || (!findFirst(element, "tableView") &&
                                         !findFirst(element, "outlineView")))
      return;
    for (const xml::Element &child : element.children)
      if (child.name == "scroller")
        scrollers.insert(&child);
  });
  return scrollers;
}

// Whether the tint color of the document changes nothing: in a XIB, and where
// the view of the controller has one of its own, even an inherited one.
bool ignoresDocumentTint(xml::Element &root) {
  bool ignores =
      has(root, "type", "com.apple.InterfaceBuilder3.CocoaTouch.XIB");
  visit(root, [&](xml::Element &element, const std::string &) {
    if (element.name == "viewController" ||
        element.name == "tableViewController")
      for (const xml::Element &view : element.children)
        if (hasKey(view, "view"))
          for (const xml::Element &child : view.children)
            ignores = ignores ||
                      (child.name == "color" && hasKey(child, "tintColor"));
  });
  return ignores;
}

// Attributes whose other values have no effect in a document with tables, so
// that only "x" is tried, which is refused: those of the views in prototypes
// that only layout by constraints reads, and the row height of a table with a
// row size. Apple's output is the same without them (measured).
std::set<std::pair<const xml::Element *, std::string>>
findIgnored(xml::Element &root) {
  std::set<std::pair<const xml::Element *, std::string>> ignored;
  visit(root, [&](xml::Element &element, const std::string &) {
    // A label that does not shrink has no use for a smallest size.
    if (element.name == "label" &&
        has(element, "adjustsFontSizeToFit", "NO"))
      for (const char *attribute : {"minimumScaleFactor", "minimumFontSize"})
        ignored.emplace(&element, attribute);
    // Calibrated white that is not opaque is refused for white.
    if (element.name == "color" &&
        has(element, "colorSpace", "calibratedWhite") &&
        has(element, "white", "1"))
      ignored.emplace(&element, "alpha");
    // Measured.
    if (element.name == "document" && ignoresDocumentTint(root))
      for (xml::Element &child : element.children)
        if (child.name == "color" && has(child, "key", "tintColor"))
          for (const char *attribute : {"red", "green", "blue", "alpha"})
            ignored.emplace(&child, attribute);
    for (const auto &attribute : element.attributes)
      if (attribute.first == "rowSizeStyle")
        ignored.emplace(&element, "rowHeight");
    if (element.name != "prototypeCellViews")
      return;
    visit(element, [&](xml::Element &below, const std::string &) {
      ignored.emplace(&below, "translatesAutoresizingMaskIntoConstraints");
    });
  });
  return ignored;
}

// The view in a content view that is neither a text view nor a table, or null.
const xml::Element *findPlainView(const xml::Element &element) {
  if (element.name == "clipView")
    for (const xml::Element &child : element.children)
      if (child.name == "subviews")
        for (const xml::Element &view : child.children)
          if (view.name == "view" || view.name == "customView")
            return &view;
  return nullptr;
}

// Whether 'mask' is the resizing mask of the table column with 'id'.
bool isMaskOf(const xml::Element &element, const xml::Element &mask,
              const std::string &id) {
  const bool column = element.name == "tableColumn" && has(element, "id", id);
  for (const xml::Element &child : element.children)
    if ((column && &child == &mask) || isMaskOf(child, mask, id))
      return true;
  return false;
}

// Whether another value makes a view or columns not fit, which is refused: the
// border and the scrollers of a scroll view with a plain view of just its size,
// the columns of tablefill.xib, tableborderless.xib and tableexact.xib that a
// change would leave without a fit, the columns of
// tableresize.xib and tablefractions.xib that follow their table, the resizing
// of the view in controller-unresized.storyboard, whose size is not that of the
// screen, the frames of constraintlines.xib, whose views have to stay in line,
// and the sizes of the views in the stack views of stacked.xib and areas.xib,
// which have to be those of their constraints.
bool hasToFit(const std::string &document, const xml::Element &root,
              const xml::Element &element, const std::string &attribute) {
  if (document == "ios/controller-unresized.storyboard")
    return attribute == "autoresizesSubviews";
  // A window controller has only the outlet of its window.
  if (element.name == "outlet" && attribute == "property" &&
      has(element, "property", "window"))
    return true;
  // The frames of the custom views, not those of the window.
  if (document == "windows/constraintlines.xib")
    return element.name == "rect" && has(element, "key", "frame") &&
           !has(element, "width", "700.0") && !has(element, "width", "700");
  if (document == "windows/stacked.xib" || document == "windows/areas.xib") {
    if (element.name == "constraint")
      return attribute == "constant" &&
             (has(element, "firstAttribute", "width") ||
              has(element, "firstAttribute", "height"));
    return element.name == "rect" &&
           (attribute == "width" || attribute == "height") &&
           has(element, "width", "30");
  }
  // The only column that follows its table gets its width from the others.
  if (document == "windows/tablefill.xib")
    return (has(element, "id", "col-31") && attribute == "width") ||
           (isMaskOf(root, element, "col-31") &&
            attribute == "resizeWithTable");
  // Without a border, columns that fill their table are not fitted again: the
  // border and the resizing of these two tables were not measured otherwise,
  // and the second column of one of them has to keep the fit.
  if (document == "windows/tableborderless.xib")
    return attribute == "borderType" ||
           ((has(element, "id", "tbl-1-0") || has(element, "id", "tbl-1-1")) &&
            (attribute == "columnResizing" ||
             attribute == "columnAutoresizingStyle")) ||
           (has(element, "id", "col-2-1") && attribute == "width") ||
           (isMaskOf(root, element, "col-2-1") &&
            attribute == "resizeWithTable");
  // No column follows the table, so they have to fit it as they are.
  if (document == "windows/tableexact.xib")
    return element.name == "tableColumn" && attribute == "width";
  if (document == "windows/tableresize.xib" ||
      document == "windows/tablefractions.xib")
    return element.name == "tableColumnResizingMask" &&
           attribute == "resizeWithTable";
  // The fonts of an attributed text are the measured ones, and its paragraphs
  // have one style. A view that is not vertically resizable has the height of
  // its scroll view, which a border changes.
  if (document == "windows/attributedtext.xib")
    return attribute == "borderType" || (element.name == "font" &&
            (has(element, "key", "NSFont") ||
             has(element, "key", "NSOriginalFont"))) ||
           element.name == "paragraphStyle";
  // Apple's ibtool writes a font of its own for a header, and only some are
  // accepted there.
  if (document == "windows/details.xib")
    return element.name == "font" &&
           has(element, "metaFont", "controlContent");
  // indicators.xib already has both styles and all sizes, and only small and
  // mini ones may spin without a layer.
  if (document == "windows/indicators.xib" ||
      document == "windows/additions.storyboard")
    return element.name == "progressIndicator" &&
           (attribute == "style" || attribute == "controlSize" ||
            attribute == "indeterminate" || attribute == "wantsLayer");
  // The title of a field with a formatter has to be a number that it writes.
  if (document == "windows/formatters.xib")
    return element.name == "textFieldCell" && attribute == "title";
  if (element.name != "scrollView" ||
      (attribute != "borderType" && attribute != "hasHorizontalScroller" &&
       attribute != "hasVerticalScroller"))
    return false;
  for (const xml::Element &child : element.children)
    if (findPlainView(child))
      return true;
  return false;
}

// What Apple's ibtool takes nothing from, with another value that is as valid
// ("" if there is none): the attributes of the content view without an id of a
// collection view cell, all of what that view drops, the size of such a cell in
// the layout of the editor or of a designable view, what only the editor
// shows (the name of a designable view and whether a simulated bar is
// translucent), the origin of a plain view in a content view and, on iOS, the
// constant of a symbolic constraint.
std::map<std::pair<const xml::Element *, std::string>, std::string>
findUnused(xml::Element &root) {
  std::map<std::pair<const xml::Element *, std::string>, std::string> unused;
  visit(root, [&](xml::Element &element, const std::string &) {
    for (const auto &attribute : element.attributes)
      if (attribute.first == "ambiguous" || attribute.first == "misplaced")
        unused[{&element, attribute.first}] = "";
    if (const xml::Element *view = findPlainView(element))
      for (const xml::Element &child : view->children)
        if (child.name == "rect")
          for (const char *attribute : {"x", "y"})
            unused[{&child, attribute}] = "7";
    for (const auto &attribute : element.attributes)
      if (attribute.first == "translucent" &&
          element.name.compare(0, 9, "simulated") == 0)
        unused[{&element, attribute.first}] =
            attribute.second == "NO" ? "YES" : "NO";
    // The constant of a symbolic constraint of iOS changes nothing.
    if (isIos(root) && element.name == "constraint" &&
        has(element, "symbolic", "YES"))
      unused[{&element, "constant"}] =
          has(element, "constant", "33") ? "34" : "33";
    // A bar of a navigation or tab bar controller is sized by UIKit.
    if (element.name == "navigationBar" || element.name == "tabBar")
      for (xml::Element &child : element.children) {
        if (child.name == "rect")
          for (const char *attribute : {"width", "height"})
            unused[{&child, attribute}] = "7";
        if (child.name == "autoresizingMask")
          for (const auto &attribute : child.attributes)
            unused[{&child, attribute.first}] = "";
      }
    // UIKit gives a toolbar its height.
    if (element.name == "toolbar")
      for (xml::Element &child : element.children)
        if (child.name == "rect")
          unused[{&child, "height"}] = "7";
    if (element.name == "designable")
      unused[{&element, "name"}] = "Other";
    if (element.name == "designable")
      for (xml::Element &child : element.children)
        for (const char *attribute : {"width", "height"})
          unused[{&child, attribute}] = "7";
    if (element.name != "collectionViewCell")
      return;
    for (xml::Element &child : element.children) {
      if (child.name == "size")
        for (const char *attribute : {"width", "height"})
          unused[{&child, attribute}] = "7";
      if (child.name != "view")
        continue;
      for (const auto &attribute : child.attributes)
        if (attribute.first == "opaque" ||
            attribute.first == "clipsSubviews" ||
            attribute.first == "multipleTouchEnabled" ||
            attribute.first == "insetsLayoutMarginsFromSafeArea")
          unused[{&child, attribute.first}] =
              attribute.second == "YES" ? "NO" : "YES";
        else if (attribute.first == "contentMode")
          unused[{&child, attribute.first}] = "top";
    }
  });
  return unused;
}

// The elements that such a content view drops, with all that is in them.
std::set<const xml::Element *> findDropped(xml::Element &root) {
  std::set<const xml::Element *> dropped;
  visit(root, [&](xml::Element &element, const std::string &) {
    if (element.name != "collectionViewCell")
      return;
    for (xml::Element &view : element.children)
      if (view.name == "view")
        for (xml::Element &child : view.children)
          if (child.name == "accessibility" || child.name == "connections" ||
              child.name == "userDefinedRuntimeAttributes")
            visit(child, [&](xml::Element &below, const std::string &) {
              dropped.insert(&below);
            });
  });
  return dropped;
}

// The parts of frames that are replaced in a document with tables: a scroll
// view gives the header its place and width, and a table its prototype views.
std::set<std::pair<const xml::Element *, std::string>>
findReplaced(xml::Element &root) {
  std::set<std::pair<const xml::Element *, std::string>> replaced;
  visit(root, [&](xml::Element &element, const std::string &) {
    if (element.name != "tableCellView" && element.name != "tableHeaderView")
      return;
    for (const xml::Element &child : element.children)
      if (child.name == "rect")
        for (const char *attribute : {"x", "y", "width"})
          replaced.emplace(&child, attribute);
  });
  return replaced;
}

// The elements that one of their parents makes special: that of a stack view,
// which may have no size, of a box, which its content view has to fit, the
// frames of a split view and the views in it, those of a tab view and the views
// of its items, the frame of the view of a controller, which the screen
// replaces, the value of a system color, which comes from a table, a converted
// color, and the two sizes of a window's content, which have to be equal. They
// have their own test.
std::set<const xml::Element *> findFixed(xml::Element &root) {
  std::set<const xml::Element *> fixed;
  visit(root, [&](xml::Element &element, const std::string &) {
    if (element.name == "splitView") {
      for (const xml::Element &child : element.children) {
        if (child.name == "rect")
          fixed.insert(&child);
        if (child.name != "subviews")
          continue;
        for (const xml::Element &pane : child.children)
          for (const xml::Element &part : pane.children)
            if (part.name == "rect")
              fixed.insert(&part);
      }
    }
    if (element.name == "tabView") {
      for (const xml::Element &child : element.children) {
        if (child.name == "rect")
          fixed.insert(&child);
        if (child.name != "tabViewItems")
          continue;
        for (const xml::Element &item : child.children)
          for (const xml::Element &view : item.children)
            for (const xml::Element &part : view.children)
              if (part.name == "rect")
                fixed.insert(&part);
      }
    }
    // The screen replaces the frame of the view of a controller.
    if (isIos(root) &&
        (element.name == "tableView" || element.name == "collectionView") &&
        hasKey(element, "view"))
      for (const xml::Element &child : element.children)
        if (child.name == "rect")
          fixed.insert(&child);
    // Black and white are the only converted colors.
    if (!isIos(root) && element.name == "color" &&
        has(element, "colorSpace", "custom") &&
        has(element, "customColorSpace", "sRGB"))
      fixed.insert(&element);
    // A constraint that only the editor has has its own test.
    if (element.name == "constraint" && has(element, "placeholder", "YES"))
      fixed.insert(&element);
    // A table scroll view of macOS gives its table and the scrollers that it
    // shows their frames.
    if (!isIos(root) &&
        (element.name == "tableView" || element.name == "outlineView"))
      for (const xml::Element &child : element.children)
        if (child.name == "rect")
          fixed.insert(&child);
    if (element.name == "scrollView" &&
        (findFirst(element, "tableView") ||
         findFirst(element, "outlineView")) &&
        !has(element, "autohidesScrollers", "YES"))
      for (const xml::Element &child : element.children)
        if (child.name == "scroller" &&
            !has(element,
                 hasKey(child, "horizontalScroller") ? "hasHorizontalScroller"
                                                     : "hasVerticalScroller",
                 "NO"))
          for (const xml::Element &part : child.children)
            if (part.name == "rect")
              fixed.insert(&part);
    if (element.name != "view" && element.name != "systemColor" &&
        element.name != "window" &&
        (element.name != "scrollView" || isIos(root)) &&
        element.name != "clipView" && element.name != "textView" &&
        element.name != "stackView" && element.name != "box")
      return;
    for (const xml::Element &child : element.children)
      if (element.name == "window"
              ? child.name == "rect" && hasKey(child, "contentRect")
              : child.name == "rect" || element.name == "systemColor")
        fixed.insert(&child);
  });
  return fixed;
}

// The first element of this name in the macOS documents.
bool findSample(const std::string &name, xml::Element &sample) {
  bool found = false;
  for (const TestDocument &document : TestDocuments) {
    xml::Element root = load(document.path);
    if (isIos(root))
      continue;
    visit(root, [&](xml::Element &element, const std::string &) {
      if (found || element.name != name)
        return;
      sample = element;
      found = true;
    });
  }
  return found;
}

// The element of 'name' with this "id".
xml::Element *findID(xml::Element &root, const char *name, const char *id) {
  xml::Element *found = nullptr;
  visit(root, [&](xml::Element &element, const std::string &) {
    if (element.name == name && has(element, "id", id))
      found = &element;
  });
  REQUIRE(found);
  return found;
}

// The first element of this name below 'root', which a change of the children
// of another one can move.
xml::Element *findFirst(xml::Element &root, const std::string &name) {
  xml::Element *found = nullptr;
  visit(root, [&](xml::Element &element, const std::string &) {
    if (!found && element.name == name)
      found = &element;
  });
  return found;
}

// Other ids for a copy, and the references inside of it along with them.
void rename(xml::Element &sample) {
  std::set<std::string> ids;
  visit(sample, [&](xml::Element &element, const std::string &) {
    for (const auto &attribute : element.attributes)
      if (attribute.first == "id")
        ids.insert(attribute.second);
  });
  visit(sample, [&](xml::Element &element, const std::string &) {
    for (auto &attribute : element.attributes)
      if (ids.count(attribute.second) &&
          (attribute.first == "id" || attribute.first == "selectedItem" ||
           attribute.first == "destination" || attribute.first == "target"))
        attribute.second += "-copy";
  });
}

// The two tests that change every part of every document take nearly all of
// the time. Each one is split, so that its parts run at the same time.
const size_t Parts = 8;

// origin.xib is left out: its views are those of the other documents, and those
// of combined.xib are its own. So are the copies with the attributes of
// attributes.xib, systemimages.xib, whose views differ only by the image, and
// tablewidths.xib, whose columns only fit with their values.
std::vector<TestDocument> documentsOfPart(size_t part) {
  std::vector<TestDocument> documents;
  for (size_t i = part; i < TestDocuments.size(); i += Parts) {
    const std::string path = TestDocuments[i].path;
    if (path != "windows/origin.xib" && path != "windows/tablewidths.xib" &&
        path != "windows/attributes-tables.xib" &&
        path != "windows/attributes-splits.xib" &&
        path != "windows/systemimages.xib" && path != "windows/combined.xib")
      documents.push_back(TestDocuments[i]);
  }
  return documents;
}

// The elements of the author's notes, of which nothing is compiled.
std::set<const xml::Element *> findNotes(xml::Element &root) {
  std::set<const xml::Element *> notes;
  visit(root, [&](xml::Element &element, const std::string &) {
    if (element.name == "attributedString" &&
        has(element, "key", "userComments"))
      visit(element, [&](xml::Element &note, const std::string &) {
        notes.insert(&note);
      });
  });
  return notes;
}

void checkUnknownNames(size_t part) {
  for (const TestDocument &document : documentsOfPart(part)) {
    xml::Element root = load(document.path);
    REQUIRE(isAccepted(compileAll(root)));
    // The children added below must not move those that are there: the sets
    // have their addresses.
    visit(root, [](xml::Element &element, const std::string &) {
      element.children.reserve(element.children.size() + 1);
    });
    // Anything goes in what is dropped.
    const std::set<const xml::Element *> dropped = findDropped(root);
    const std::set<const xml::Element *> notes = findNotes(root);
    visit(root, [&](xml::Element &element, const std::string &) {
      if (dropped.count(&element) || notes.count(&element))
        return;
      ut::Context context(std::string(document.path) + " " + element.name);
      element.attributes.emplace_back("unknown", "1");
      checkRefused(root);
      element.attributes.pop_back();

      element.children.push_back(xml::Element());
      element.children.back().name = "unknown";
      checkRefused(root);
      element.children.pop_back();
    });
  }
}

std::string getValue(const xml::Element &element, const std::string &name) {
  for (const auto &attribute : element.attributes)
    if (attribute.first == name)
      return attribute.second;
  return std::string();
}

// Whether the value of the attribute changes nothing for this element, while it
// does for others.
bool isWithoutEffect(const xml::Element &element,
                     const std::string &attribute) {
  // A text view that does not scroll does not say that it clips.
  if (element.name == "textView" && attribute == "clipsSubviews")
    return getValue(element, "scrollEnabled") == "NO";
  // Only a material has styles of vibrancy.
  if (element.name == "vibrancyEffect" && attribute == "style") {
    for (const xml::Element &child : element.children)
      if (child.name == "blurEffect")
        return getValue(child, "style").find("Material") == std::string::npos;
    return false;
  }
  // A stopped indicator that hides when it stops is hidden in any case.
  if (element.name == "activityIndicatorView" && attribute == "hidden")
    return getValue(element, "hidesWhenStopped") == "YES" &&
           getValue(element, "animating") != "YES";
  // The largest number of 32 bits is no maximum.
  if (attribute == "maximumNumberOfTouches")
    return getValue(element, attribute) == "4294967295";
  // The first attribute that names a system color counts.
  return element.name == "color" &&
         ((attribute == "cocoaTouchSystemColor" &&
           (!getValue(element, "systemColor").empty() ||
            !getValue(element, "xcode11CocoaTouchSystemColor").empty())) ||
          (attribute == "xcode11CocoaTouchSystemColor" &&
           !getValue(element, "systemColor").empty()));
}

// Whether 'element' is one of those of RemovedIfLaidOut.
bool isLaidOut(xml::Element &root, const xml::Element &element) {
  const std::string id = getValue(element, "id");
  bool laidOut = false;
  visit(root, [&](xml::Element &parent, const std::string &name) {
    for (const xml::Element &child : parent.children) {
      if (&child == &element &&
          (parent.name == "objects" ||
           (parent.name == "subviews" && name == "stackView")))
        laidOut = true;
      // A stack view constrains itself, too.
      if (&parent == &element && element.name == "stackView" &&
          child.name == "subviews" && !child.children.empty())
        laidOut = true;
      if (child.name != "constraints")
        continue;
      for (const xml::Element &constraint : child.children) {
        const std::string first = getValue(constraint, "firstItem");
        // A placeholder counts too, although it has no object.
        if (first == id || getValue(constraint, "secondItem") == id ||
            (first.empty() && &parent == &element))
          laidOut = true;
      }
    }
  });
  return laidOut;
}

// The id of an element that the mask with the entry 'entry' can name and does
// not, empty if there is none. A subview has to be one that no constraint
// names, and a constraint about a masked subview cannot be replaced.
std::string findOtherInMask(xml::Element &root, const xml::Element &entry) {
  std::string other;
  visit(root, [&](xml::Element &owner, const std::string &) {
    for (const xml::Element &variation : owner.children) {
      if (variation.name != "variation")
        continue;
      for (const xml::Element &mask : variation.children) {
        std::set<std::string> named;
        bool found = false;
        for (const xml::Element &child : mask.children) {
          found = found || &child == &entry;
          named.insert(getValue(child, "reference"));
        }
        if (!found)
          continue;
        // A constraint about a subview that the variation masks has to stay.
        std::set<std::string> views;
        for (const xml::Element &sibling : variation.children)
          if (getValue(sibling, "key") == "subviews")
            for (const xml::Element &child : sibling.children)
              views.insert(getValue(child, "reference"));
        const std::string kind = getValue(mask, "key");
        bool tied = false;
        for (const xml::Element &list : owner.children)
          for (const xml::Element &candidate : list.children)
            tied = tied || (getValue(candidate, "id") ==
                                getValue(entry, "reference") &&
                            (views.count(getValue(candidate, "firstItem")) ||
                             views.count(getValue(candidate, "secondItem"))));
        if (tied)
          continue;
        for (const xml::Element &list : owner.children)
          if (list.name == kind)
            for (const xml::Element &candidate : list.children) {
              const std::string id = getValue(candidate, "id");
              if (named.count(id))
                continue;
              bool constrained = false;
              if (kind == "subviews")
                visit(root, [&](xml::Element &parent, const std::string &) {
                  for (const xml::Element &child : parent.children)
                    constrained = constrained ||
                                  getValue(child, "firstItem") == id ||
                                  getValue(child, "secondItem") == id;
                });
              if (!constrained)
                other = id;
            }
      }
    }
  });
  return other;
}

// Wrong values are refused and other ones change the output.
// The view b of windows/constraints.xib has a placeholder for a height of 11,
// which only its tie to the height of a overrides. A change of these values
// breaks the tie, and targets before 15.0 are then refused.
bool isOfTie(const std::string &path, const xml::Element &element,
             const std::string &attribute, const std::string &value) {
  return path == "windows/constraints.xib" &&
         ((element.name == "rect" && attribute == "height" && value == "40") ||
          (attribute == "constant" && has(element, "id", "a-h")));
}

void checkChangedValues(size_t part) {
  for (const TestDocument &document : documentsOfPart(part)) {
    xml::Element root = load(document.path);
    const std::vector<std::string> original = compileAll(root);
    REQUIRE(isAccepted(original));
    const std::set<const xml::Element *> fixed = findFixed(root);
    const std::set<const xml::Element *> scrollers = findTableScrollers(root);
    const auto ignored = findIgnored(root);
    const auto unused = findUnused(root);
    const std::set<const xml::Element *> dropped = findDropped(root);
    const auto replaced = findReplaced(root);
    const std::set<const xml::Element *> notes = findNotes(root);
    visit(root, [&](xml::Element &element, const std::string &parent) {
      // The place on the canvas, which changes nothing.
      if (element.name == "point" || fixed.count(&element) ||
          notes.count(&element))
        return;
      for (size_t i = 0; i < element.attributes.size(); ++i) {
        const std::string attribute = element.attributes[i].first;
        const std::string value = element.attributes[i].second;
        // See "a table scroll view hides and shows its scrollers".
        if (attribute == "hidden" && scrollers.count(&element))
          continue;
        if (replaced.count({&element, attribute}) ||
            isIdentity(element.name, attribute) ||
            document::isDesignAttribute(element.name, parent, isIos(root),
                                         attribute))
          continue;
        ut::Context context(std::string(document.path) + " " +
                            element.name + " " + attribute + "=" + value);
        // An option of a binding takes any key, and a value of its type.
        if (parent == "dictionary") {
          if (element.name != "string" && attribute == "value") {
            element.attributes[i].second = "x";
            checkRefused(root);
          }
          element.attributes[i].second =
              attribute == "key"        ? value + "x"
              : element.name != "bool"  ? "77"
              : value == "YES"          ? "NO"
                                        : "YES";
          checkChanged(root, original);
          element.attributes[i].second = value;
          continue;
        }
        // The key decides what the element is.
        if (dropped.count(&element) &&
            !(element.name == "accessibility" && attribute == "key")) {
          element.attributes[i].second = "x";
          CHECK(compileAll(root) == original);
          element.attributes[i].second = value;
          continue;
        }
        const auto other = unused.find({&element, attribute});
        if (other != unused.end()) {
          element.attributes[i].second = "x";
          // Any text is a name.
          if (element.name != "designable" || attribute != "name")
            checkRefused(root);
          else
            CHECK(compileAll(root) == original);
          if (!other->second.empty()) {
            element.attributes[i].second = other->second;
            CHECK(compileAll(root) == original);
          }
          element.attributes[i].second = value;
          continue;
        }
        if (ignored.count({&element, attribute})) {
          element.attributes[i].second = "x";
          checkRefused(root);
          element.attributes[i].second = value;
          continue;
        }
        const std::vector<const Attribute *> rows = findAttributes(
            element.name, attribute, isIos(root), document.storyboard);
        CHECK(!rows.empty());
        if (rows.empty())
          continue;

        if (element.name == "customObject" && attribute == "customClass" &&
            isFixedPlaceholder(element)) {
          element.attributes[i].second = "Other";
          checkRefused(root);
          element.attributes[i].second = value;
          continue;
        }
        for (const Attribute *entry : rows) {
          if (entry->wrong) {
            element.attributes[i].second = entry->wrong;
            checkRefused(root);
            element.attributes[i].second = value;
          }
          if (hasToFit(document.path, root, element, attribute) ||
              isWithoutEffect(element, attribute))
            continue;
          const bool ifLaidOut =
              entry->other && entry->other == std::string(RemovedIfLaidOut);
          if (entry->other == Removed || ifLaidOut) {
            const bool changes = !ifLaidOut || isLaidOut(root, element);
            const auto removed = element.attributes[i];
            element.attributes.erase(element.attributes.begin() + i);
            if (changes)
              checkChanged(root, original);
            else
              CHECK(compileAll(root) == original);
            element.attributes.insert(element.attributes.begin() + i, removed);
          } else if (entry->other == std::string(OtherInMask)) {
            const std::string id = findOtherInMask(root, element);
            if (!id.empty()) {
              element.attributes[i].second = id;
              checkChanged(root, original);
              element.attributes[i].second = value;
            }
          } else if (*entry->other && value != entry->other) {
            element.attributes[i].second = entry->other;
            if (isOfTie(document.path, element, attribute, value)) {
              CHECK_EQ(compile(root, target::Version(14, 0)), "");
              CHECK(compile(root, target::Version(15, 0)) != original[1]);
            } else {
              checkChanged(root, original);
            }
            element.attributes[i].second = value;
          }
        }
      }
    });
  }
}

} // unnamed namespace

// Which segue it names changes nothing.
TEST("the reference of a tie breaking segue changes nothing") {
  xml::Element root = load("ios/other-controllers.storyboard");
  const std::vector<std::string> original = compileAll(root);
  REQUIRE(isAccepted(original));
  size_t found = 0;
  visit(root, [&](xml::Element &element, const std::string &) {
    for (auto &attribute : element.attributes) {
      if (element.name != "segue" || attribute.first != "reference")
        continue;
      const std::string value = attribute.second;
      attribute.second = "s2";
      CHECK(compileAll(root) == original);
      attribute.second = value;
      ++found;
    }
  });
  CHECK_EQ(found, 1u);
}

// attributes-splits.xib is too large to change every part of it; its split
// views write the key of the clipping themselves.
TEST("the clipping of split views and their panes changes the output") {
  xml::Element root = load("windows/attributes-splits.xib");
  const std::vector<std::string> original = compileAll(root);
  REQUIRE(isAccepted(original));
  size_t found = 0;
  visit(root, [&](xml::Element &element, const std::string &) {
    for (auto &attribute : element.attributes) {
      if (attribute.first != "clipsToBounds")
        continue;
      ut::Context context(element.name + " " + attribute.second);
      const std::string value = attribute.second;
      attribute.second = value == "YES" ? "NO" : "YES";
      checkChanged(root, original);
      attribute.second = value;
      ++found;
    }
  });
  CHECK(found > 1);
}

TEST("an element outside of its place is refused") {
  xml::Element root = load("windows/controls.xib");
  REQUIRE(isAccepted(compileAll(root)));
  for (size_t i = 0; i < appkit::ElementCount; ++i) {
    const nib::Element &entry = appkit::Elements[i];
    xml::Element sample;
    ut::Context context(entry.name);
    CHECK(findSample(entry.name, sample));
    rename(sample);
    std::vector<const char *> wrong = {"buttonCell", "menu", "connections",
                                       "font", "button"};
    if (!(entry.roles & nib::AsObject))
      wrong.push_back("objects");
    if (std::string(entry.name) != "menuItem")
      wrong.push_back("items");
    // The first <subviews> is that of the content view of the window.
    if (!(entry.roles & nib::AsSubview))
      wrong.push_back("subviews");
    for (const char *place : wrong) {
      ut::Context where(std::string(entry.name) + " in " + place);
      xml::Element *parent = findFirst(root, place);
      REQUIRE(parent);
      parent->children.push_back(sample);
      checkRefused(root);
      findFirst(root, place)->children.pop_back();
    }
  }
}

// A view at the origin has the size of its frame in another key, which its
// class rule needs to have. A new class of views belongs into the document.
TEST("every kind of view is compiled at the origin") {
  std::set<std::string> found;
  xml::Element root = load("windows/origin.xib");
  visit(root, [&](xml::Element &element, const std::string &) {
    for (const xml::Element &child : element.children) {
      std::string key, x, y;
      for (const auto &attribute : child.attributes) {
        if (attribute.first == "key")
          key = attribute.second;
        if (attribute.first == "x")
          x = attribute.second;
        if (attribute.first == "y")
          y = attribute.second;
      }
      const auto zero = [](const std::string &value) {
        return value == "0" || value == "0.0";
      };
      if (child.name == "rect" && key == "frame" && zero(x) && zero(y))
        found.insert(element.name);
    }
  });
  CHECK(isAccepted(compileAll(root)));
  for (size_t i = 0; i < appkit::ElementCount; ++i) {
    const nib::Element &entry = appkit::Elements[i];
    ut::Context context(entry.name);
    // A clip view does not fill its scroll view at the origin.
    if ((entry.roles & nib::IsView) && std::string(entry.name) != "clipView")
      CHECK(found.count(entry.name));
  }
}

// A class rule that lacks the key of an attribute must not be found out only
// when the object is written.
TEST("common attributes of the views of iOS give no internal error") {
  // A null value removes the attribute.
  const std::pair<const char *, const char *> changes[] = {
      {"hidden", "YES"},
      {"tag", "1"},
      {"clipsSubviews", "YES"},
      {"userInteractionEnabled", "NO"},
      {"opaque", "YES"},
      {"opaque", nullptr},
      {"multipleTouchEnabled", "YES"},
      {"clearsContextBeforeDrawing", "NO"},
      {"autoresizesSubviews", "NO"},
      {"alpha", "0.5"},
      {"contentMode", "center"},
      {"semanticContentAttribute", "spatial"}};
  std::set<std::string> done;
  for (const TestDocument &document : TestDocuments) {
    if (std::string(document.path).compare(0, 4, "ios/") != 0)
      continue;
    xml::Element root = load(document.path);
    visit(root, [&](xml::Element &element, const std::string &) {
      bool view = element.name == "refreshControl";
      for (const xml::Element &child : element.children)
        view |= child.name == "rect" && has(child, "key", "frame");
      if (!view || !done.insert(element.name).second)
        return;
      for (const auto &change : changes) {
        ut::Context context(element.name + " " + change.first);
        const auto before = element.attributes;
        auto &attributes = element.attributes;
        for (size_t i = attributes.size(); i-- > 0;)
          if (attributes[i].first == change.first)
            attributes.erase(attributes.begin() + i);
        if (change.second)
          attributes.emplace_back(change.first, change.second);
        std::string text, messages;
        write(root, text);
        element.attributes = before;
        document::Problems problems;
        document::Document parsed;
        REQUIRE(parsed.parse(util::toBytes(text), problems));
        target::Target target;
        target.platform = target::IOS;
        target.deployment = target.runtime = target::Version(12, 0);
        target.localized = true;
        nib::Result result;
        uikit::compile(parsed, target, result, problems);
        for (const auto &problem : problems.get())
          messages += problem.message + "\n";
        CHECK(messages.find("Internal error") == std::string::npos);
      }
    });
  }
  CHECK(done.count("refreshControl"));
}

TEST("subviews of what has none are refused") {
  xml::Element root = load("windows/controls.xib");
  REQUIRE(isAccepted(compileAll(root)));
  xml::Element subviews;
  subviews.name = "subviews";
  for (const char *name : {"button", "textField", "box", "popUpButton"}) {
    xml::Element *found = findFirst(root, name);
    ut::Context context(name);
    REQUIRE(found);
    found->children.push_back(subviews);
    checkRefused(root);
    found->children.pop_back();
  }
}

namespace {

} // unnamed namespace

TEST("a screen's frame allows one value, a system color's value any") {
  xml::Element root = load("launch/safearea.storyboard");
  const std::vector<std::string> original = compileAll(root);
  REQUIRE(isAccepted(original));
  for (const xml::Element *element : findFixed(root)) {
    xml::Element &target = const_cast<xml::Element &>(*element);
    for (auto &attribute : target.attributes) {
      ut::Context context(target.name + " " + attribute.first);
      const std::string value = attribute.second;
      if (attribute.first == "width" || attribute.first == "height") {
        attribute.second = "300"; // no effect with a device
        CHECK(compileAll(root) == original);
      } else if (attribute.first != "key") {
        attribute.second = "0.5";
        // A color space has to be a known one.
        if (target.name == "color" &&
            attribute.first.find("olorSpace") == std::string::npos)
          CHECK(compileAll(root) == original);
        else
          checkRefused(root);
      }
      attribute.second = value;
    }
  }
}

TEST("the content of a window has the size of its view") {
  xml::Element root = load("windows/first.xib");
  REQUIRE(isAccepted(compileAll(root)));
  int count = 0;
  for (const xml::Element *element : findFixed(root)) {
    xml::Element &target = const_cast<xml::Element &>(*element);
    for (auto &attribute : target.attributes) {
      if (attribute.first != "width" && attribute.first != "height")
        continue;
      ut::Context context(target.name + " " + attribute.first);
      const std::string value = attribute.second;
      attribute.second = "7";
      checkRefused(root);
      attribute.second = value;
      ++count;
    }
  }
  CHECK_EQ(count, 4);
}

// Apple's ibtool places the content view and the text view itself, so their
// frames change nothing while the maximum size is above them.
TEST("the frames inside of a scroll view change only the maximum size") {
  xml::Element root = load("windows/scroll.xib");
  const std::vector<std::string> original = compileAll(root);
  REQUIRE(isAccepted(original));
  int frames = 0, maximums = 0;
  visit(root, [&](xml::Element &element, const std::string &) {
    if (element.name != "clipView" && element.name != "textView")
      return;
    for (xml::Element &target : element.children) {
      if (target.name != "rect")
        continue;
      for (auto &attribute : target.attributes) {
        if (attribute.first == "key")
          continue;
        ut::Context context(element.name + " " + attribute.first);
        const std::string value = attribute.second;
        attribute.second = "400";
        CHECK(compileAll(root) == original);
        attribute.second = value;
        ++frames;
      }
    }
  });
  visit(root, [&](xml::Element &element, const std::string &) {
    if (element.name != "size" || !hasKey(element, "maxSize"))
      return;
    for (auto &attribute : element.attributes) {
      if (attribute.first != "width" && attribute.first != "height")
        continue;
      ut::Context context("maxSize " + attribute.first);
      const std::string value = attribute.second;
      attribute.second = "600";
      checkChanged(root, original);
      attribute.second = value;
      ++maximums;
    }
  });
  CHECK(frames > 0);
  CHECK_EQ(maximums, 4);
}

// A width of 0 is kept for a scroller only.
TEST("a scroll view without a size is refused") {
  xml::Element root = load("windows/scroll.xib");
  REQUIRE(isAccepted(compileAll(root)));
  for (xml::Element &child : findFirst(root, "scrollView")->children) {
    if (child.name != "rect")
      continue;
    for (auto &attribute : child.attributes)
      if (attribute.first == "width") {
        attribute.second = "0";
        checkRefused(root);
      }
  }
}

TEST("unknown line amounts of a table without a header view are refused") {
  // The second scroll view of the document has such a table, whose columns are
  // 146 points wide with their spacing, in a clip view of 202.
  const std::string document = harness::readData("windows/tables.xib");
  const std::string filling = harness::change(
      document, "<tableColumn width=\"80\"", "<tableColumn width=\"136\"");
  const std::string styled = harness::change(
      document, "<tableView tableStyle=\"plain\" rowSizeStyle=\"medium\"",
      "<tableView rowSizeStyle=\"medium\"");
  const struct {
    const std::string &document;
    const char *target;
    int status;
  } rows[] = {{document, "15.0", 0},
              {filling, "14.0", 0},
              {filling, "15.0", 1},
              {styled, "15.0", 1}};
  for (const auto &row : rows) {
    ut::Context context(row.target);
    const harness::Result result = harness::compile(
        "tables.xib", row.document,
        {"--target-device", "mac", "--minimum-deployment-target", row.target});
    CHECK_EQ(result.status, row.status);
    if (row.status)
      CHECK_CONTAINS(result.out, "line scroll amounts that are not known");
  }
}

// Columns that Apple's ibtool stretches or narrows to another table than the
// measured ones are refused.
TEST("table columns that were not measured to fill their table are refused") {
  const std::string document = harness::readData("windows/tablefill.xib");
  const struct {
    const char *what, *from, *to;
  } rows[] = {
      {"a content view of another width than its table",
       "x=\"1\" y=\"24\" width=\"389\"", "x=\"1\" y=\"24\" width=\"390\""},
      {"a largest width on the way", "maxWidth=\"1000\"",
       "maxWidth=\"190\""},
      {"too wide columns that get narrower in turn", "headerView=\"hdr-5\"",
       "headerView=\"hdr-5\" columnAutoresizingStyle=\"sequential\""},
  };
  for (const auto &row : rows) {
    ut::Context context(row.what);
    const harness::Result result = harness::compile(
        "tablefill.xib", harness::change(document, row.from, row.to),
        {"--target-device", "mac", "--minimum-deployment-target", "14.0"});
    CHECK_EQ(result.status, 1);
    CHECK_CONTAINS(result.out, "whose columns Apple's ibtool would resize");
  }
}

// A smallest width of 0 is left out, and a column narrower than 10 points is
// refused: Apple's ibtool writes 10 for it.
TEST("small widths of table columns") {
  const std::string document = harness::change(
      harness::readData("windows/tables.xib"),
      "<tableColumn width=\"80\" minWidth=\"40\"",
      "<tableColumn width=\"80\" minWidth=\"0\"");
  const struct {
    const char *width;
    int status;
  } rows[] = {{"10", 0}, {"9", 1}, {"0", 1}};
  for (const auto &row : rows) {
    ut::Context context(row.width);
    const harness::Result result = harness::compile(
        "tables.xib",
        harness::change(document, "<tableColumn width=\"80\"",
                        "<tableColumn width=\"" + std::string(row.width) +
                            "\""),
        {"--target-device", "mac", "--minimum-deployment-target", "14.0"});
    CHECK_EQ(result.status, row.status);
    if (row.status)
      CHECK_CONTAINS(result.out, "attribute \"width\"");
  }
}

TEST("views that do not fill their split view are refused") {
  xml::Element root = load("windows/splits.xib");
  REQUIRE(isAccepted(compileAll(root)));
  xml::Element *split = findFirst(root, "splitView");
  for (xml::Element &child : split->children) {
    if (child.name != "subviews")
      continue;
    for (xml::Element &pane : child.children)
      for (xml::Element &part : pane.children) {
        if (part.name != "rect")
          continue;
        for (auto &attribute : part.attributes) {
          const std::string value = attribute.second;
          if (attribute.first == "key")
            continue;
          ut::Context context(attribute.first + "=" + value);
          attribute.second = value + ".5";
          if (value.find('.') == std::string::npos)
            checkRefused(root);
          attribute.second = value;
        }
      }
  }
}

// Apple's tool gives the same output whatever the color is.
TEST("the tint color of a document that no view takes changes nothing") {
  for (const char *path : {"ios/document-tint.xib",
                           "ios/controller-tint-inherited.storyboard"}) {
    ut::Context context(path);
    xml::Element root = load(path);
    const std::vector<std::string> original = compileAll(root);
    int count = 0;
    for (xml::Element &child : root.children)
      if (child.name == "color")
        for (auto &attribute : child.attributes)
          if (attribute.first == "red" || attribute.first == "green") {
            const std::string value = attribute.second;
            attribute.second = "0.9";
            CHECK(compileAll(root) == original);
            attribute.second = value;
            ++count;
          }
    CHECK_EQ(count, 2);
  }
}

// Apple's tool gives the same output for both (measured 2026-12-31).
TEST("a title as a string element gives the same output") {
  int count = 0;
  for (const TestDocument &document : TestDocuments) {
    xml::Element root = load(document.path);
    if (isIos(root))
      continue;
    const std::vector<std::string> original = compileAll(root);
    visit(root, [&](xml::Element &element, const std::string &) {
      if (element.name != "buttonCell" && element.name != "textFieldCell" &&
          element.name != "menuItem")
        return;
      for (size_t i = 0; i < element.attributes.size(); ++i) {
        if (element.attributes[i].first != "title")
          continue;
        ut::Context context(std::string(document.path) + " " + element.name +
                            " " + element.attributes[i].second);
        const xml::Element before = element;
        xml::Element text;
        text.name = "string";
        text.attributes.emplace_back("key", "title");
        text.text = element.attributes[i].second;
        element.attributes.erase(element.attributes.begin() + i);
        element.children.push_back(text);
        CHECK(compileAll(root) == original);
        element = before;
        ++count;
        break;
      }
    });
  }
  CHECK(count > 0);
}

TEST("an outlet and an action to another object change the output") {
  const struct {
    const char *element, *attribute;
  } rows[] = {{"outlet", "destination"}, {"action", "target"}};
  xml::Element root = load("menus/menu.xib");
  const std::vector<std::string> original = compileAll(root);
  REQUIRE(isAccepted(original));
  for (const auto &row : rows) {
    int count = 0;
    visit(root, [&](xml::Element &element, const std::string &) {
      if (element.name != row.element)
        return;
      for (auto &attribute : element.attributes) {
        if (attribute.first != row.attribute)
          continue;
        ut::Context context(std::string(row.element) + " " +
                            attribute.second);
        const std::string value = attribute.second;
        // The font manager and the delegate are both in the document.
        attribute.second = value == "fnt-1" ? "del-1" : "fnt-1";
        checkChanged(root, original);
        attribute.second = value;
        ++count;
      }
    });
    CHECK(count > 0);
  }
}

TEST("a constraint that only the editor has is not in the NIB") {
  xml::Element root = load("ios/constraints.xib");
  const std::vector<std::string> original = compileAll(root);
  REQUIRE(isAccepted(original));
  xml::Element &constraint = *findID(root, "constraint", "p01-co-001");
  constraint.attributes.emplace_back("priority", "1001");
  checkRefused(root);
  constraint.attributes.pop_back();
  for (auto &attribute : constraint.attributes)
    if (attribute.first == "constant")
      attribute.second = "51";
  CHECK(compileAll(root) == original);
  for (size_t i = 0; i < constraint.attributes.size(); ++i)
    if (constraint.attributes[i].first == "placeholder")
      constraint.attributes.erase(constraint.attributes.begin() + i--);
  checkChanged(root, original);
}

TEST("unknown attributes and elements are refused, part 1") {
  checkUnknownNames(0);
}

TEST("unknown attributes and elements are refused, part 2") {
  checkUnknownNames(1);
}

TEST("unknown attributes and elements are refused, part 3") {
  checkUnknownNames(2);
}

TEST("unknown attributes and elements are refused, part 4") {
  checkUnknownNames(3);
}

TEST("unknown attributes and elements are refused, part 5") {
  checkUnknownNames(4);
}

TEST("unknown attributes and elements are refused, part 6") {
  checkUnknownNames(5);
}

TEST("unknown attributes and elements are refused, part 7") {
  checkUnknownNames(6);
}

TEST("unknown attributes and elements are refused, part 8") {
  checkUnknownNames(7);
}

TEST("wrong and other values, part 1") { checkChangedValues(0); }

TEST("wrong and other values, part 2") { checkChangedValues(1); }

TEST("wrong and other values, part 3") { checkChangedValues(2); }

TEST("wrong and other values, part 4") { checkChangedValues(3); }

TEST("wrong and other values, part 5") { checkChangedValues(4); }

TEST("wrong and other values, part 6") { checkChangedValues(5); }

TEST("wrong and other values, part 7") { checkChangedValues(6); }

TEST("wrong and other values, part 8") { checkChangedValues(7); }

TEST("another item or attribute of a constraint changes the output") {
  const struct {
    const char *id, *attribute, *value;
  } rows[] = {{"v-bl", "firstItem", "c"},
              {"v-bt", "secondItem", "c"},
              {"v-al", "firstAttribute", "trailing"},
              {"v-al", "secondAttribute", "trailing"}};
  xml::Element root = load("windows/constraints.xib");
  const std::vector<std::string> original = compileAll(root);
  REQUIRE(isAccepted(original));
  for (const auto &row : rows) {
    ut::Context context(std::string(row.id) + " " + row.attribute);
    int count = 0;
    visit(root, [&](xml::Element &element, const std::string &) {
      if (element.name != "constraint" || !has(element, "id", row.id))
        return;
      const std::vector<std::pair<std::string, std::string>> before =
          element.attributes;
      for (auto &attribute : element.attributes)
        if (attribute.first == row.attribute)
          attribute.second = row.value;
      checkChanged(root, original);
      element.attributes = before;
      ++count;
    });
    CHECK_EQ(count, 1);
  }
}

// Apple's tool writes nothing for a view that no constraint is about.
TEST("a view without constraints needs no mask key") {
  xml::Element root = load("windows/constraints.xib");
  xml::Element view;
  view.name = "customView";
  view.attributes = {{"id", "e"}};
  xml::Element rect;
  rect.name = "rect";
  rect.attributes = {{"key", "frame"}, {"x", "380"}, {"y", "0"},
                     {"width", "10"}, {"height", "10"}};
  view.children.push_back(rect);
  xml::Element *list = findFirst(root, "subviews");
  REQUIRE(list);
  list->children.push_back(view);
  const std::vector<std::string> original = compileAll(root);
  REQUIRE(isAccepted(original));
  findFirst(root, "subviews")->children.back().attributes.emplace_back(
      "translatesAutoresizingMaskIntoConstraints", "NO");
  CHECK(compileAll(root) == original);
}

// aligned.xib with only the two text fields that constraints are about.
xml::Element loadHeld() {
  xml::Element root = load("windows/aligned.xib");
  xml::Element *list = findFirst(root, "subviews");
  REQUIRE(list);
  list->children.resize(2);
  return root;
}

void setHeight(xml::Element &root, const std::string &height) {
  xml::Element *window = findFirst(root, "window");
  REQUIRE(window);
  for (xml::Element &child : window->children)
    if (child.name == "rect" && has(child, "key", "contentRect"))
      for (auto &attribute : child.attributes)
        if (attribute.first == "height")
          attribute.second = height;
}

TEST("a window may have another size than a view that constraints hold") {
  xml::Element root = loadHeld();
  const std::vector<std::string> original = compileAll(root);
  REQUIRE(isAccepted(original));
  setHeight(root, "101");
  checkChanged(root, original);
  // The views keep the frames of the document.
  for (const std::string &output : compileAll(root)) {
    CHECK(output.find("{{20, 56}, {200, 24}}") != std::string::npos);
    CHECK(output.find("{{226, 60}, {27, 16}}") != std::string::npos);
    CHECK(output.find("{300, 100}") != std::string::npos);
  }

  // Not with a subview that no constraint is about, or one that also follows
  // its mask.
  xml::Element free = load("windows/aligned.xib");
  setHeight(free, "101");
  checkRefused(free);
  xml::Element *list = findFirst(root, "subviews");
  auto &attributes = list->children[0].attributes;
  const auto before = attributes;
  for (size_t i = 0; i < attributes.size(); ++i)
    if (attributes[i].first ==
        "translatesAutoresizingMaskIntoConstraints") {
      attributes.erase(attributes.begin() + i);
      break;
    }
  CHECK(attributes.size() < before.size());
  checkRefused(root);
}

TEST("a window may not have another size than a view with a free axis") {
  xml::Element root = loadHeld();
  setHeight(root, "101");
  REQUIRE(isAccepted(compileAll(root)));
  // Nothing says where the first field is from top to bottom.
  for (const char *id : {"k2", "k4"}) {
    xml::Element *view = findID(root, "view", "cv");
    for (xml::Element &list : view->children)
      for (size_t i = 0; list.name == "constraints" &&
                         i < list.children.size(); ++i)
        if (has(list.children[i], "id", id))
          list.children.erase(list.children.begin() + i);
  }
  checkRefused(root);
}

// Apple's tool writes its own mask for them, up to macOS 15.0 also over one
// of the document (measured).
TEST("the mask of a view that is not translated counts from macOS 15.0 on") {
  xml::Element root = loadHeld();
  const std::vector<std::string> original = compileAll(root);
  REQUIRE(isAccepted(original));
  xml::Element mask;
  mask.name = "autoresizingMask";
  mask.attributes = {{"key", "autoresizingMask"}, {"widthSizable", "YES"}};
  findFirst(root, "subviews")->children[0].children.push_back(mask);
  const std::vector<std::string> outputs = compileAll(root);
  const std::vector<target::Version> deployments = getDeployments(false);
  for (size_t i = 0; i < deployments.size(); ++i)
    CHECK_EQ(outputs[i] == original[i],
             deployments[i] < target::Version(15, 0));
}

// A constraint of the content view with 'attributes'.
xml::Element makeConstraint(const std::string &placeholder) {
  xml::Element constraint;
  constraint.name = "constraint";
  constraint.attributes = {{"id", "zz"},
                           {"firstAttribute", "width"},
                           {"constant", "5"}};
  if (!placeholder.empty())
    constraint.attributes.emplace_back("placeholder", placeholder);
  return constraint;
}

TEST("a constraint is refused everywhere but in the list of a view") {
  xml::Element root = load("windows/constraints.xib");
  REQUIRE(isAccepted(compileAll(root)));
  std::set<std::string> places;
  visit(root, [&](xml::Element &element, const std::string &) {
    if (element.name == "constraints")
      return;
    ut::Context context(element.name);
    for (const char *placeholder : {"", "YES"}) {
      element.children.push_back(makeConstraint(placeholder));
      checkRefused(root);
      element.children.pop_back();
    }
    // A list in an element that is no view, or a second one.
    bool view = element.name == "view" || element.name == "customView";
    for (const xml::Element &child : element.children)
      view = view && child.name != "constraints";
    if (!view) {
      xml::Element list;
      list.name = "constraints";
      list.children.push_back(makeConstraint(""));
      element.children.push_back(list);
      checkRefused(root);
      element.children.pop_back();
    }
    places.insert(element.name);
  });
  CHECK(places.size() > 5);
}

TEST("a list of constraints has nothing else") {
  xml::Element root = load("windows/constraints.xib");
  REQUIRE(isAccepted(compileAll(root)));
  xml::Element *list = findFirst(root, "constraints");
  REQUIRE(list);
  for (const char *name : {"unknown", "constraints", "view"}) {
    ut::Context context(name);
    xml::Element child;
    child.name = name;
    child.attributes = {{"id", "zz"}};
    list->children.push_back(child);
    checkRefused(root);
    list->children.pop_back();
  }
}

TEST("placeholders alone do not hold a view that is not translated") {
  xml::Element root = load("windows/aligned.xib");
  REQUIRE(isAccepted(compileAll(root)));
  int count = 0;
  visit(root, [&](xml::Element &element, const std::string &) {
    if (element.name == "constraint" &&
        (has(element, "firstItem", "l") || has(element, "id", "k5"))) {
      element.attributes.emplace_back("placeholder", "YES");
      ++count;
    }
  });
  CHECK(count > 0);
  checkRefused(root);
}

TEST("the numbers of stack views and progress indicators have a range") {
  xml::Element root = load("windows/aligned.xib");
  const std::vector<std::string> original = compileAll(root);
  REQUIRE(isAccepted(original));
  const struct {
    const char *element, *first, *second, *accepted, *refused;
  } rows[] = {
      {"stackView", "horizontalStackHuggingPriority",
       "verticalStackHuggingPriority", "-1000", "-1001"},
      {"stackView", "horizontalStackHuggingPriority",
       "verticalStackHuggingPriority", "100000", "100001"},
      {"stackView", "verticalClippingResistancePriority", nullptr, "-1",
       "-1001"},
      {"stackView", "horizontalClippingResistancePriority", nullptr, "1001",
       "100001"},
      {"stackView", "spacing", nullptr, "-5", "-6"},
      {"stackView", "spacing", nullptr, "1000", "1001"},
      {"progressIndicator", "maxValue", nullptr, "-100", "-101"},
      {"progressIndicator", "maxValue", nullptr, "100000", "100001"},
  };
  for (const auto &row : rows) {
    ut::Context context(std::string(row.first) + " " + row.accepted);
    xml::Element copy = root;
    xml::Element *element = findFirst(copy, row.element);
    REQUIRE(element);
    const auto set = [&](const char *name, const char *value) {
      if (!name)
        return;
      for (auto &attribute : element->attributes)
        if (attribute.first == name) {
          attribute.second = value;
          return;
        }
      element->attributes.emplace_back(name, value);
    };
    set(row.first, row.accepted);
    set(row.second, row.accepted);
    checkChanged(copy, original);
    set(row.first, row.refused);
    set(row.second, row.refused);
    checkRefused(copy);
  }
}

// Both are written, and only together are they accepted.
TEST("orientation with alignment and both hugging priorities change") {
  xml::Element root = load("windows/aligned.xib");
  const std::vector<std::string> original = compileAll(root);
  REQUIRE(isAccepted(original));
  const std::vector<std::vector<std::pair<std::string, std::string>>> rows = {
      {{"orientation", "vertical"}, {"alignment", "leading"}},
      {{"horizontalStackHuggingPriority", "700"},
       {"verticalStackHuggingPriority", "700"}},
  };
  for (const auto &row : rows) {
    ut::Context context(row[0].first);
    xml::Element copy = root;
    xml::Element *element = findFirst(copy, "stackView");
    REQUIRE(element);
    for (const auto &change : row)
      for (auto &attribute : element->attributes)
        if (attribute.first == change.first)
          attribute.second = change.second;
    checkChanged(copy, original);
  }
}

TEST("a stack view may have no width but not a negative one") {
  xml::Element root = load("windows/aligned.xib");
  const std::vector<std::string> original = compileAll(root);
  REQUIRE(isAccepted(original));
  int count = 0;
  visit(root, [&](xml::Element &element, const std::string &) {
    if (element.name != "stackView" || !has(element, "id", "s2"))
      return;
    for (auto &attribute : element.children[0].attributes) {
      if (attribute.first != "width")
        continue;
      attribute.second = "0";
      checkChanged(root, original);
      attribute.second = "-1";
      checkRefused(root);
      ++count;
    }
  });
  CHECK_EQ(count, 1);
}

// Apple's tool gives the same output for both (measured with 33, 2026-12-31).
TEST("a number next to a symbolic constant changes nothing") {
  xml::Element root = load("windows/constraints.xib");
  const std::vector<std::string> original = compileAll(root);
  REQUIRE(isAccepted(original));
  int count = 0;
  visit(root, [&](xml::Element &element, const std::string &) {
    if (element.name != "constraint" || !has(element, "id", "v-cl"))
      return;
    element.attributes.emplace_back("constant", "33");
    CHECK(compileAll(root) == original);
    element.attributes.pop_back();
    ++count;
  });
  CHECK_EQ(count, 1);
}

// Apple's tool places it (measured, 2026-12-31); with constraints the frames
// of the document have to be those.
TEST("a box places its content view") {
  xml::Element root = load("windows/boxes.xib");
  const std::vector<std::string> original = compileAll(root);
  REQUIRE(isAccepted(original));
  const auto widen = [](xml::Element &document, const char *id) {
    visit(document, [&](xml::Element &element, const std::string &) {
      if (element.name != "view" || !has(element, "id", id))
        return;
      for (auto &attribute : element.children[0].attributes)
        if (attribute.first == "width")
          attribute.second = "100";
    });
  };
  xml::Element free = root;
  widen(free, "c2"); // of a box without constraints
  CHECK(compileAll(free) == original);
  widen(root, "c1"); // of a box that has some
  checkRefused(root);
}

TEST("an order that needs a missing frame is refused") {
  xml::Element root = load("windows/boxes.xib");
  REQUIRE(isAccepted(compileAll(root)));
  xml::Element *content = findID(root, "view", "c1");
  content->children.erase(content->children.begin()); // its frame
  for (xml::Element &list : content->children)
    if (list.name == "subviews") {
      xml::Element second = list.children[0];
      second.attributes = {{"id", "v2"}};
      second.children.resize(1);
      list.children.push_back(second);
    }
  xml::Element constraint = makeConstraint("");
  constraint.attributes = {{"id", "extra"},
                           {"firstItem", "v2"},
                           {"firstAttribute", "leading"},
                           {"secondItem", "b1"},
                           {"secondAttribute", "leading"},
                           {"constant", "20"}};
  for (xml::Element &list : findID(root, "box", "b1")->children)
    if (list.name == "constraints")
      list.children.push_back(constraint);
  checkRefused(root);
}

void removeConstraints(xml::Element &element) {
  for (size_t i = 0; i < element.children.size();)
    if (element.children[i].name == "constraints")
      element.children.erase(element.children.begin() + i);
    else
      removeConstraints(element.children[i++]);
}

TEST("a constraint of another view does not lay out a stack view") {
  xml::Element root = load("windows/stacked.xib");
  removeConstraints(root);
  xml::Element view;
  view.name = "customView";
  view.attributes = {{"id", "alone"}};
  xml::Element rect;
  rect.name = "rect";
  rect.attributes = {{"key", "frame"}, {"x", "0.0"}, {"y", "0.0"},
                     {"width", "5"}, {"height", "5"}};
  xml::Element constraint = makeConstraint("");
  constraint.attributes = {{"id", "w9"}, {"firstAttribute", "width"},
                           {"constant", "5"}};
  xml::Element list;
  list.name = "constraints";
  list.children = {constraint};
  view.children = {rect, list};
  xml::Element *objects = findFirst(root, "objects");
  REQUIRE(objects);
  objects->children.push_back(view);
  checkRefused(root);
}

TEST("a mask without its key is not read ahead") {
  xml::Element root = load("windows/stacked.xib");
  REQUIRE(isAccepted(compileAll(root)));
  xml::Element *view = findID(root, "view", "cv");
  for (xml::Element &mask : view->children)
    if (mask.name == "autoresizingMask")
      mask.attributes.erase(mask.attributes.begin()); // "key"
  checkRefused(root);
}

TEST("a color with components has no name") {
  xml::Element root = load("windows/oldlooks.xib");
  REQUIRE(isAccepted(compileAll(root)));
  xml::Element *cell = findID(root, "textFieldCell", "lk-1-c");
  for (xml::Element &color : cell->children)
    if (color.name == "color" && has(color, "key", "textColor"))
      color.attributes = {{"key", "textColor"}, {"name", "unsupported"},
                          {"white", "0.5"}, {"alpha", "1"},
                          {"colorSpace", "deviceWhite"}};
  checkRefused(root);
}

TEST("an attribute of a safe area guide is not read for placeholders") {
  xml::Element root = load("windows/guides.xib");
  for (const char *id : {"c1", "c2"})
    findID(root, "constraint", id)->attributes.emplace_back("placeholder",
                                                            "YES");
  REQUIRE(isAccepted(compileAll(root)));
  findID(root, "viewLayoutGuide", "g1")
      ->attributes.emplace_back(
          "translatesAutoresizingMaskIntoConstraints", "YES");
  checkRefused(root);
}

// Each is written by the class rules of the controller or refused by name:
// an attribute that only the rules do not know ends in an internal error.
void checkSharedAttributes(xml::Element &root, xml::Element &element) {
  const std::vector<std::pair<const char *, const char *>> attributes = {
      {"title", "T"},
      {"storyboardIdentifier", "Other"},
      {"useStoryboardIdentifierAsRestorationIdentifier", "YES"},
      {"restorationIdentifier", "R"},
      {"automaticallyAdjustsScrollViewInsets", "NO"},
      {"modalTransitionStyle", "crossDissolve"},
      {"modalPresentationStyle", "fullScreen"},
      {"extendedLayoutIncludesOpaqueBars", "YES"},
      {"hidesBottomBarWhenPushed", "YES"}};
  const auto original = element.attributes;
  for (const auto &attribute : attributes) {
    ut::Context context(element.name + " " + attribute.first);
    element.attributes = original;
    bool found = false;
    for (auto &entry : element.attributes)
      if (entry.first == attribute.first) {
        entry.second = attribute.second;
        found = true;
      }
    if (!found)
      element.attributes.emplace_back(attribute.first, attribute.second);
    std::string text;
    write(root, text);
    document::Problems problems;
    document::Document document;
    REQUIRE(document.parse(util::toBytes(text), problems));
    target::Target target;
    target.platform = target::IOS;
    target.deployment = target.runtime = target::Version(17, 0);
    nib::Result result;
    uikit::compile(document, target, result, problems);
    document.reportUnread(problems);
    for (const document::Problem &problem : problems.get())
      CHECK_EQ(problem.message.find("Internal error"), std::string::npos);
  }
  element.attributes = original;
}

TEST("the attributes that controllers share, on each controller") {
  std::set<std::string> controllers;
  for (const TestDocument &document : TestDocuments) {
    xml::Element root = load(document.path);
    if (!isIos(root) || compile(root, target::Version(17, 0)).empty())
      continue;
    visit(root, [&](xml::Element &element, const std::string &) {
      // One of each kind is enough.
      if (uikit::getControllerClass(element.name) &&
          controllers.insert(element.name).second)
        checkSharedAttributes(root, element);
    });
  }
  // No document has these: a player controller without a view stands in.
  for (const char *name :
       {"tableViewController", "collectionViewController"}) {
    xml::Element root = load("ios/other-controllers.storyboard");
    visit(root, [&](xml::Element &element, const std::string &) {
      if (element.name == "avPlayerViewController" &&
          controllers.insert(name).second) {
        element.name = name;
        checkSharedAttributes(root, element);
      }
    });
  }
  // Every element that getControllerClass() knows.
  CHECK_EQ(controllers.size(), 10u);
}

// Apple's ibtool takes random ones at each run.
TEST("the UUIDs of a storyboard depend on the whole document") {
  const std::string text = harness::readData("windows/controllers.storyboard");
  std::string changed = text;
  const size_t title = changed.find("title=\"Restore\"");
  REQUIRE(title != std::string::npos);
  changed.replace(title, 15, "title=\"Revert!\"");
  std::vector<std::set<std::string>> found;
  for (const std::string &input : {text, text, changed}) {
    document::Problems problems;
    document::Document document;
    REQUIRE(document.parse(util::toBytes(input), problems));
    target::Target target;
    target.platform = target::MACOS;
    target.deployment = target.runtime = target::Version(14, 0);
    nib::Result result;
    REQUIRE(appkit::compile(document, target, result, problems));
    std::set<std::string> uuids;
    for (const nib::Nib &nib : result.nibs) {
      const std::string data = util::toString(nib.data);
      for (size_t i = 0; i + 36 <= data.size(); ++i)
        if (isUUID(data, i))
          uuids.insert(data.substr(i, 36));
    }
    found.push_back(uuids);
  }
  REQUIRE(!found[0].empty());
  CHECK(found[1] == found[0]);
  for (const std::string &uuid : found[2])
    CHECK(!found[0].count(uuid));
}
