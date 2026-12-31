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

#include "document/reader.h"

#include "common/base/util/text.h"

#include <cerrno>
#include <cmath>
#include <cstdlib>

namespace document {

bool parseInteger(const std::string &text, int64_t &value) {
  const bool negative = !text.empty() && text[0] == '-';
  const size_t start = negative ? 1 : 0;
  // Every number of 18 digits fits.
  if (text.size() == start || text.size() - start > 18)
    return false;
  value = 0;
  for (size_t i = start; i < text.size(); ++i) {
    if (text[i] < '0' || text[i] > '9')
      return false;
    value = value * 10 + (text[i] - '0');
  }
  if (negative)
    value = -value;
  return true;
}

bool parseNumber(const std::string &text, double &value) {
  // strtod() also takes spaces, hexadecimal numbers and words.
  if (text.empty() || text.size() > 64 ||
      text.find_first_not_of("0123456789+-.eE") != std::string::npos)
    return false;
  char *end = nullptr;
  errno = 0;
  value = std::strtod(text.c_str(), &end);
  // ERANGE: the number is too large or too small for a double.
  return end == text.c_str() + text.size() && errno != ERANGE &&
         std::isfinite(value);
}

std::string describe(const Node &node) {
  std::string text = "<" + node.getName();
  if (!node.getKey().empty())
    text += " key=\"" + node.getKey() + "\"";
  return text + ">";
}

Reader::Reader(const Node &node, Problems &problems)
    : node(node), problems(problems) {
  node.read = true;
  find("id");
}

const std::string *Reader::find(const char *attribute) {
  for (size_t i = 0; i < node.attributes.size(); ++i) {
    if (node.attributes[i].first == attribute) {
      node.readAttributes[i] = true;
      return &node.attributes[i].second;
    }
  }
  return nullptr;
}

void Reader::skip() {
  std::vector<const Node *> stack(1, &node);
  while (!stack.empty()) {
    const Node &at = *stack.back();
    stack.pop_back();
    at.read = at.readText = true;
    at.readAttributes.assign(at.attributes.size(), true);
    stack.insert(stack.end(), at.children.begin(), at.children.end());
  }
}

bool Reader::has(const char *attribute) const {
  for (const auto &entry : node.attributes)
    if (entry.first == attribute)
      return true;
  return false;
}

void Reader::expect(const char *attribute, const char *only) {
  if (text(attribute, "") != only)
    refuse(attribute);
}

bool Reader::requireID() {
  if (!node.getID().empty())
    return true;
  refuseElement("without an id is not supported");
  return false;
}

void Reader::refuse(const char *attribute) {
  const std::string *value = find(attribute);
  problems.add(node, "The value \"" + (value ? *value : std::string()) +
                         "\" of the attribute \"" + attribute + "\" of " +
                         describe(node) + " is not supported.");
}

void Reader::refuseElement(const std::string &reason) {
  problems.add(node, describe(node) + " " + reason + ".");
}

std::string Reader::text(const char *attribute, const char *missing) {
  const std::string *value = find(attribute);
  return value ? *value : std::string(missing);
}

bool Reader::flag(const char *attribute, bool missing) {
  const std::string *value = find(attribute);
  if (!value)
    return missing;
  if (*value != "YES" && *value != "NO")
    refuse(attribute);
  return *value == "YES";
}

bool Reader::yes(const char *attribute) {
  if (!has(attribute))
    return false;
  expect(attribute, "YES");
  return true;
}

int64_t Reader::integer(const char *attribute, int64_t missing) {
  const std::string *value = find(attribute);
  int64_t number = missing;
  if (value && !parseInteger(*value, number)) {
    refuse(attribute);
    return missing;
  }
  return number;
}

double Reader::number(const char *attribute, double missing) {
  const std::string *value = find(attribute);
  double number = missing;
  if (value && !parseNumber(*value, number)) {
    refuse(attribute);
    return missing;
  }
  return number;
}

int64_t Reader::choice(const char *attribute, const Choice *choices,
                       int64_t missing) {
  const std::string *value = find(attribute);
  if (!value)
    return missing;
  for (; choices->name; ++choices)
    if (*value == choices->name)
      return choices->value;
  refuse(attribute);
  return missing;
}

std::string Reader::content() {
  node.readText = true;
  return node.text;
}

std::string Reader::string(const char *key, const char *missing) {
  const Node *element = child("string", key);
  if (!element)
    return text(key, missing);
  if (has(key))
    refuse(key);
  Reader inner(*element, problems);
  const bool base64 = inner.yes("base64-UTF8");
  const std::string content = inner.content();
  if (!base64)
    return content;
  std::string decoded;
  if (!util::decodeBase64(content, decoded) || !util::isUTF8(decoded) ||
      decoded.find('\0') != std::string::npos)
    inner.refuseElement("is not base64 of a text");
  return decoded;
}

const Node *Reader::reference(const char *attribute) {
  const std::string *id = find(attribute);
  if (!id)
    return nullptr;
  if (const Node *found = node.owner->find(*id))
    return found;
  refuse(attribute);
  return nullptr;
}

const Node *Reader::child(const char *element, const char *key) {
  const Node *found = nullptr;
  for (const Node *candidate : node.getChildren()) {
    if (candidate->getName() != element || candidate->getKey() != key)
      continue;
    if (found) {
      problems.add(*candidate, describe(node) + " has two " +
                                   describe(*candidate) + ".");
      return found;
    }
    found = candidate;
    for (size_t i = 0; i < candidate->attributes.size(); ++i)
      if (candidate->attributes[i].first == "key")
        candidate->readAttributes[i] = true;
  }
  return found;
}

const std::string *findValue(const Node &node, const char *attribute) {
  for (const auto &entry : node.getAttributes())
    if (entry.first == attribute)
      return &entry.second;
  return nullptr;
}

const Node *findChild(const Node &node, const char *element, const char *key) {
  for (const Node *child : node.getChildren())
    if (child->getName() == element && child->getKey() == key)
      return child;
  return nullptr;
}

} // namespace document
