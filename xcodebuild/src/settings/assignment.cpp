/***********************************************************************
 *  OSXCross xcodebuild                                                *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see xcodebuild/COPYING.                     *
 ***********************************************************************/


#include "settings/assignment.h"

#include "common/base/util/text.h"

#include <string>
#include <utility>
#include <vector>

namespace settings {
namespace {

bool isConditionParameter(const std::string &name) {
  return name == "sdk" || name == "arch" || name == "config" ||
         name == "variant";
}

// "sdk=macosx*" -> one condition. A comma is part of the pattern: Apple's
// xcodebuild never applies [sdk=macosx*,arch=x86_64], so it is not a list
// of conditions.
bool parseCondition(const std::string &text, bool xcconfig,
                    std::vector<Condition> &conditions) {
  const size_t equals = text.find('=');

  if (equals == std::string::npos)
    return false;

  Condition condition;
  condition.parameter = text.substr(0, equals);
  condition.pattern = text.substr(equals + 1);

  if (xcconfig)
    condition.parameter = util::trimBlanks(condition.parameter);

  if (condition.parameter.empty() ||
      (!xcconfig && !isConditionParameter(condition.parameter)))
    return false;

  conditions.push_back(condition);
  return true;
}

} // unnamed namespace

void ConditionValues::set(const std::string &parameter,
                          const std::string &value) {
  for (auto &entry : values) {
    if (entry.first == parameter) {
      entry.second = value;
      return;
    }
  }

  values.push_back(std::make_pair(parameter, value));
}

const std::string *ConditionValues::get(const std::string &parameter) const {
  for (const auto &entry : values) {
    if (entry.first == parameter)
      return &entry.second;
  }

  return nullptr;
}

bool isSettingName(const std::string &name) {
  if (name.empty() || (name[0] >= '0' && name[0] <= '9'))
    return false;

  for (char c : name) {
    if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
          (c >= '0' && c <= '9') || c == '_'))
      return false;
  }

  return true;
}

bool parseKey(const std::string &key, bool xcconfig, Assignment &assignment) {
  const std::string text = xcconfig ? util::trimBlanks(key) : key;
  const size_t bracket = text.find('[');

  assignment.name = util::trimBlanks(text.substr(0, bracket));
  assignment.conditions.clear();

  if (!isSettingName(assignment.name))
    return false;

  size_t pos = bracket;

  while (pos != std::string::npos && pos < text.size()) {
    if (text[pos] != '[')
      return false;

    const size_t close = text.find(']', pos);

    if (close == std::string::npos ||
        !parseCondition(text.substr(pos + 1, close - pos - 1), xcconfig,
                        assignment.conditions))
      return false;

    pos = xcconfig ? text.find_first_not_of(" \t", close + 1) : close + 1;
  }

  return true;
}

bool matchPattern(const std::string &pattern, const std::string &text) {
  // Greedy matching with backtracking to the last '*'.
  size_t p = 0;
  size_t t = 0;
  size_t star = std::string::npos;
  size_t mark = 0;

  while (t < text.size()) {
    if (p < pattern.size() && pattern[p] == '*') {
      star = p++;
      mark = t;
    } else if (p < pattern.size() &&
               (pattern[p] == '?' || pattern[p] == text[t])) {
      ++p;
      ++t;
    } else if (star != std::string::npos) {
      p = star + 1;
      t = ++mark;
    } else {
      return false;
    }
  }

  while (p < pattern.size() && pattern[p] == '*')
    ++p;

  return p == pattern.size();
}

bool matchConditions(const std::vector<Condition> &conditions,
                     const ConditionValues &values) {
  for (const Condition &condition : conditions) {
    const std::string *value = values.get(condition.parameter);

    if (condition.pattern != "*" &&
        (!value || !matchPattern(condition.pattern, *value)))
      return false;
  }

  return true;
}

} // namespace settings
