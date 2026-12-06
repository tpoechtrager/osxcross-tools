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

#include <string>
#include <utility>
#include <vector>

namespace settings {
namespace {

std::string trim(const std::string &text) {
  const size_t start = text.find_first_not_of(" \t");

  if (start == std::string::npos)
    return std::string();

  return text.substr(start, text.find_last_not_of(" \t") - start + 1);
}

// "sdk=macosx*,arch=x86_64" -> two conditions.
bool parseConditions(const std::string &text,
                     std::vector<Condition> &conditions) {
  size_t start = 0;

  for (;;) {
    const size_t comma = text.find(',', start);
    const std::string part = text.substr(
        start, comma == std::string::npos ? std::string::npos
                                          : comma - start);
    const size_t equals = part.find('=');

    if (equals == std::string::npos)
      return false;

    Condition condition;
    condition.parameter = trim(part.substr(0, equals));
    condition.pattern = trim(part.substr(equals + 1));

    if (condition.parameter.empty())
      return false;

    conditions.push_back(condition);

    if (comma == std::string::npos)
      return true;

    start = comma + 1;
  }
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

bool parseKey(const std::string &key, Assignment &assignment) {
  const std::string text = trim(key);
  const size_t bracket = text.find('[');

  assignment.name = trim(text.substr(0, bracket));
  assignment.conditions.clear();

  if (!isSettingName(assignment.name))
    return false;

  size_t pos = bracket;

  while (pos != std::string::npos && pos < text.size()) {
    if (text[pos] != '[')
      return false;

    const size_t close = text.find(']', pos);

    if (close == std::string::npos ||
        !parseConditions(text.substr(pos + 1, close - pos - 1),
                         assignment.conditions))
      return false;

    pos = text.find_first_not_of(" \t", close + 1);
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
    } else if (p < pattern.size() && pattern[p] == text[t]) {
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

    if (!value || !matchPattern(condition.pattern, *value))
      return false;
  }

  return true;
}

} // namespace settings
