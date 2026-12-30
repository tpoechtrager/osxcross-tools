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
// change the output. A new attribute in a document needs an entry here.

#include <functional>
#include <set>

#include "appkit/compile.h"
#include "common/base/xml/element.h"
#include "document/design-names.h"
#include "harness/nib-query.h"
#include "test-framework/test.h"

namespace {

const char *const Documents[] = {"menus/menu.xib", "menus/main.storyboard"};

// Stands for removing the attribute.
const char *const Removed = nullptr;

struct Attribute {
  const char *element, *attribute;
  // A value that has to be refused; null if every text is valid.
  const char *wrong;
  // Another valid value, or Removed; NoOther if there is only one.
  const char *other;
};

const char *const NoOther = "";
// The id of another object of the document.
const char *const AnotherObject = "@";

// The second exception list of the plan (only one value is supported) are the
// rows with NoOther.
const Attribute Attributes[] = {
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
    {"userDefaultsController", "representsSharedInstance", "NO", NoOther},
    {"menu", "title", nullptr, "Other"},
    {"menu", "systemMenu", "x", "window"},
    {"menu", "key", "x", NoOther},
    {"modifierMask", "key", "x", NoOther},
    {"string", "key", "x", NoOther},
    {"modifierMask", "shift", "NO", Removed},
    {"modifierMask", "control", "NO", Removed},
    {"modifierMask", "option", "NO", Removed},
    {"modifierMask", "command", "NO", Removed},
    {"menuItem", "title", nullptr, "Other"},
    {"menuItem", "keyEquivalent", nullptr, "z"},
    {"menuItem", "identifier", "", "other"},
    {"menuItem", "tag", "x", "8"},
    {"menuItem", "enabled", "YES", Removed},
    {"menuItem", "alternate", "NO", Removed},
    {"menuItem", "isSeparatorItem", "NO", Removed},
    {"outlet", "property", nullptr, "other"},
    {"outlet", "destination", "x", AnotherObject},
    {"action", "selector", nullptr, "other:"},
    {"action", "target", "x", AnotherObject},
};

// Ids are names: references and localized texts show them, and these changes
// would only break references.
bool isIdentity(const std::string &element, const std::string &attribute) {
  return attribute == "id" && element != "application";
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
  if (element.name == "string")
    out += escape(element.text);
  for (const xml::Element &child : element.children)
    write(child, out);
  out += "</" + element.name + ">";
}

// The NIBs of the document, "" if it is refused.
std::string compile(const xml::Element &root) {
  std::string text;
  write(root, text);
  document::Problems problems;
  document::Document document;
  if (!document.parse(util::toBytes(text), problems))
    return std::string();
  target::Target target;
  target.deployment = target.runtime = target::Version(14, 0);
  target.localized = true;
  nib::Result result;
  if (!appkit::compile(document, target, result, problems))
    return std::string();
  document.reportUnread(problems);
  if (!problems.empty())
    return std::string();
  std::string output;
  for (const nib::Nib &nib : result.nibs)
    output += util::toString(nib.data);
  return output;
}

// Calls 'check' for every element.
void visit(xml::Element &element,
           const std::function<void(xml::Element &)> &check) {
  check(element);
  for (size_t i = 0; i < element.children.size(); ++i)
    visit(element.children[i], check);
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

// The first of these objects that the document has and that 'value' does not
// name.
std::string getAnotherObject(const xml::Element &root,
                             const std::string &value) {
  std::string text;
  write(root, text);
  for (const char *id : {"fnt-1", "del-1", "app-1"})
    if (value != id && text.find(" id=\"" + std::string(id) + "\"") !=
                           std::string::npos)
      return id;
  return std::string();
}

const Attribute *findAttribute(const std::string &element,
                               const std::string &attribute) {
  for (const Attribute &entry : Attributes)
    if (element == entry.element && attribute == entry.attribute)
      return &entry;
  return nullptr;
}

} // unnamed namespace

TEST("unknown attributes and elements are refused") {
  for (const char *name : Documents) {
    xml::Element root = load(name);
    REQUIRE(compile(root) != "");
    visit(root, [&](xml::Element &element) {
      ut::Context context(std::string(name) + " " + element.name);
      element.attributes.emplace_back("unknown", "1");
      CHECK_EQ(compile(root), "");
      element.attributes.pop_back();

      element.children.push_back(xml::Element());
      element.children.back().name = "unknown";
      CHECK_EQ(compile(root), "");
      element.children.pop_back();
    });
  }
}

TEST("wrong values are refused and other ones change the output") {
  for (const char *name : Documents) {
    xml::Element root = load(name);
    const std::string original = compile(root);
    REQUIRE(original != "");
    visit(root, [&](xml::Element &element) {
      // The place on the canvas, which changes nothing.
      if (element.name == "point")
        return;
      for (size_t i = 0; i < element.attributes.size(); ++i) {
        const std::string attribute = element.attributes[i].first;
        const std::string value = element.attributes[i].second;
        if (isIdentity(element.name, attribute) ||
            document::isDesignAttribute(element.name, attribute))
          continue;
        ut::Context context(std::string(name) + " " + element.name + " " +
                            attribute + "=" + value);
        const Attribute *entry = findAttribute(element.name, attribute);
        CHECK(entry);
        if (!entry)
          continue;

        if (element.name == "customObject" && attribute == "customClass" &&
            isFixedPlaceholder(element)) {
          element.attributes[i].second = "Other";
          CHECK_EQ(compile(root), "");
          element.attributes[i].second = value;
          continue;
        }
        if (entry->wrong) {
          element.attributes[i].second = entry->wrong;
          CHECK_EQ(compile(root), "");
          element.attributes[i].second = value;
        }
        if (entry->other == Removed) {
          const auto removed = element.attributes[i];
          element.attributes.erase(element.attributes.begin() + i);
          const std::string output = compile(root);
          CHECK(output != "");
          CHECK(output != original);
          element.attributes.insert(element.attributes.begin() + i, removed);
        } else if (*entry->other && value != entry->other) {
          element.attributes[i].second =
              entry->other == AnotherObject ? getAnotherObject(root, value)
                                            : entry->other;
          const std::string output = compile(root);
          CHECK(output != "");
          CHECK(output != original);
          element.attributes[i].second = value;
        }
      }
    });
  }
}
