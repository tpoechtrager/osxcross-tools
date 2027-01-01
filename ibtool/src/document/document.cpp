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

#include "document/document.h"

#include "common/base/util/text.h"
#include "common/base/xml/element.h"
#include "document/design-names.h"
#include "document/reader.h"

namespace document {

namespace {

// Text is part of these elements; anywhere else only white space may be.
bool hasText(const std::string &element) {
  return element == "string" || element == "mutableString" ||
         element == "mutableData";
}

bool hasControls(const std::string &text) {
  for (const char c : text)
    if (static_cast<unsigned char>(c) < 0x20 && c != '\t' && c != '\n')
      return true;
  return false;
}

bool isWhiteSpace(const std::string &text) {
  return text.find_first_not_of(" \t\r\n") == std::string::npos;
}

// Apple's tool ignores text in the items of a menu of macOS, such as a "+"
// that stayed behind a merge: measured with signs, words, entities and CDATA
// before, between and after the items. It does so elsewhere too, but only this
// list is accepted.
bool isIgnoredText(const xml::Element &root, const std::string &element,
                   const std::string &parent) {
  if (element != "items" || parent != "menu")
    return false;
  for (const auto &attribute : root.attributes)
    if (attribute.first == "targetRuntime")
      return attribute.second == "MacOSX.Cocoa";
  return false;
}

// The data with each CR LF and CR as LF, as XML reads it. False for a
// control character that XML does not allow.
bool normalize(const util::Bytes &data, std::string &out) {
  out.reserve(data.size());
  for (size_t i = 0; i < data.size(); ++i) {
    const char c = static_cast<char>(data[i]);
    if (c == '\r') {
      out += '\n';
      if (i + 1 < data.size() && data[i + 1] == '\n')
        ++i;
    } else if (data[i] < 0x20 && c != '\t' && c != '\n') {
      return false;
    } else {
      out += c;
    }
  }
  return true;
}

// Apple's tool fails for other characters, orders long numbers, leading zeros
// and other negative numbers in its own way, and the corpus has none of them.
bool isSupportedID(const std::string &id) {
  for (const char c : id)
    if (!(c >= '0' && c <= '9') && !(c >= 'a' && c <= 'z') &&
        !(c >= 'A' && c <= 'Z') && c != '-')
      return false;
  if (!id.empty() && id[0] == '-')
    return id == "-1" || id == "-2" || id == "-3";
  if (id.find_first_not_of("0123456789") != std::string::npos)
    return true;
  return id.size() <= 18 && (id.size() < 2 || id[0] != '0');
}

// The encoding that the XML declaration names, in lower case, or "".
std::string getDeclaredEncoding(const std::string &text) {
  const size_t start = text.compare(0, 3, "\xEF\xBB\xBF") == 0 ? 3 : 0;
  if (text.compare(start, 5, "<?xml") != 0)
    return std::string();
  const size_t end = text.find("?>", start);
  const size_t name = text.find("encoding", start);
  if (name >= end)
    return std::string();
  const size_t open = text.find_first_of("\"'", name);
  if (open >= end)
    return std::string();
  const size_t close = text.find(text[open], open + 1);
  if (close >= end)
    return std::string();
  std::string encoding = text.substr(open + 1, close - open - 1);
  for (char &c : encoding)
    if (c >= 'A' && c <= 'Z')
      c = static_cast<char>(c - 'A' + 'a');
  return encoding;
}

} // unnamed namespace

bool Document::parse(const util::Bytes &data, Problems &problems) {
  nodes.clear();
  ids.clear();
  hash = {{0xcbf29ce484222325u, 0x84222325cbf29ce4u}};
  for (uint64_t &word : hash)
    for (const unsigned char byte : data)
      word = (word ^ byte) * 0x100000001b3u;
  named.clear();

  std::string text;
  if (data.size() > MaxSize) {
    problems.add("The document is larger than 64 MB.");
    return false;
  }
  if (!normalize(data, text) || !util::isUTF8(text)) {
    problems.add("The document is not UTF-8 text.");
    return false;
  }

  const std::string encoding = getDeclaredEncoding(text);
  if (!encoding.empty() && encoding != "utf-8") {
    problems.add("The encoding \"" + encoding + "\" is not supported.");
    return false;
  }

  xml::Settings settings;
  settings.internalSubset = xml::Settings::REFUSE;
  settings.maxElements = 1000000;
  xml::Element root;
  xml::Error error;
  if (!xml::parse(text.data(), text.size(), settings, root, error)) {
    problems.add("The document is not well-formed XML (at byte " +
                 std::to_string(error.offset) + ").");
    return false;
  }

  // Without recursion: the elements that are still to be added, with their
  // parent, the next one last.
  std::vector<std::pair<const xml::Element *, Node *>> stack;
  stack.emplace_back(&root, nullptr);
  while (!stack.empty()) {
    const xml::Element &element = *stack.back().first;
    Node *parent = stack.back().second;
    stack.pop_back();

    nodes.emplace_back(new Node);
    Node &node = *nodes.back();
    node.name = element.name;
    node.text = element.text;
    node.attributes = element.attributes;
    node.parent = parent;
    node.owner = this;
    node.index = nodes.size() - 1;
    if (parent)
      parent->children.push_back(&node);

    bool controls = hasControls(node.text);
    for (const auto &attribute : node.attributes) {
      controls = controls || hasControls(attribute.second);
      if (attribute.first == "id")
        node.id = attribute.second;
      else if (attribute.first == "key")
        node.key = attribute.second;
    }
    if (controls)
      problems.add(node, "<" + node.name + "> has a control character.");
    if (!hasText(node.name) && !isWhiteSpace(node.text) &&
        !isIgnoredText(root, node.name, parent ? parent->name : std::string()))
      problems.add(node, "<" + node.name + "> cannot have text.");
    if (!node.id.empty() && !ids.emplace(node.id, &node).second)
      problems.add(node, "The id \"" + node.id + "\" is used twice.");
    // The id of a <device> is its name, as "retina6_1", and of no object.
    if (node.name != "device" && !isSupportedID(node.id))
      problems.add(node, "The id \"" + node.id + "\" is not supported.");

    for (size_t i = element.children.size(); i > 0; --i)
      stack.emplace_back(&element.children[i - 1], &node);
  }

  beginPass();
  return problems.empty();
}

const Node *Document::find(const std::string &id) const {
  const auto at = ids.find(id);
  return at == ids.end() ? nullptr : at->second;
}

const std::vector<const Node *> &
Document::findNamed(const Node &list, const std::string &element,
                    const std::string &name) const {
  static const std::vector<const Node *> None;
  auto at = named.find(&list);
  if (at == named.end()) {
    at = named.emplace(&list, decltype(named)::mapped_type()).first;
    for (const Node *child : list.getChildren())
      for (const auto &attribute : child->getAttributes())
        if (attribute.first == "name")
          at->second[std::make_pair(child->getName(), attribute.second)]
              .push_back(child);
  }
  const auto found = at->second.find(std::make_pair(element, name));
  return found == at->second.end() ? None : found->second;
}

void Document::beginPass() {
  for (const auto &node : nodes) {
    node->read = false;
    node->readText = false;
    node->readAttributes.assign(node->attributes.size(), false);
  }
}

void Document::reportUnread(Problems &problems) const {
  bool ios = false;
  for (const auto &attribute : getRoot().getAttributes())
    if (attribute.first == "targetRuntime")
      ios = attribute.second == "iOS.CocoaTouch";

  std::vector<const Node *> stack(1, &getRoot());
  while (!stack.empty()) {
    const Node &node = *stack.back();
    stack.pop_back();

    if (!node.read) {
      if (!isDesignElement(node))
        problems.add(node, describe(node) + " is not supported here.");
      continue;
    }

    for (size_t i = 0; i < node.attributes.size(); ++i) {
      const std::string &name = node.attributes[i].first;
      const Node *parent = node.getParent();
      if (!node.readAttributes[i] &&
          !isDesignAttribute(node.name,
                             parent ? parent->getName() : std::string(), ios,
                             name))
        problems.add(node, "The attribute \"" + name + "\" of " +
                               describe(node) + " with the value \"" +
                               node.attributes[i].second +
                               "\" is not supported here.");
    }
    if (hasText(node.name) && !node.readText && !node.text.empty())
      problems.add(node, "The text of " + describe(node) +
                             " is not supported here.");

    for (size_t i = node.children.size(); i > 0; --i)
      stack.push_back(node.children[i - 1]);
  }
}

} // namespace document
