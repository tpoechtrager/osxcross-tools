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

#include "shared/constraints.h"

#include <cstdint>
#include <cstdio>
#include <string>

namespace shared {

namespace {

const document::Choice Relations[] = {
    {"lessThanOrEqual", -1}, {"greaterThanOrEqual", 1}, {nullptr, 0}};

// A number of a multiplier. Apple's ibtool keeps the six significant digits
// that "%g" prints, and ignores the multiplier if the document or that form
// has an exponent.
bool parsePart(const std::string &text, double &value) {
  if (text.find_first_not_of("0123456789.") != std::string::npos ||
      !document::parseNumber(text, value))
    return false;
  char rounded[32];
  std::snprintf(rounded, sizeof(rounded), "%g", value);
  return document::parseNumber(rounded, value) &&
         std::string(rounded).find('e') == std::string::npos && value > 0;
}

// "0.75" or "32:35", with the precision of a float.
bool readMultiplier(document::Reader &reader, double &multiplier) {
  const std::string text = reader.text("multiplier", "1");
  const size_t colon = text.find(':');
  double value = 0, divisor = 1;
  if (!parsePart(text.substr(0, colon), value) ||
      (colon != std::string::npos &&
       !parsePart(text.substr(colon + 1), divisor))) {
    reader.refuse("multiplier");
    return false;
  }
  // Positive and finite: both parts are from 0.0001 to 999999.
  multiplier = static_cast<float>(value / divisor);
  return true;
}

} // unnamed namespace

bool readConstraint(document::Reader &reader,
                    const document::Choice *attributes,
                    Constraint &constraint) {
  constraint.symbol = nullptr;
  constraint.firstAttribute = static_cast<Attribute>(
      reader.choice("firstAttribute", attributes, NONE));
  constraint.secondAttribute = static_cast<Attribute>(
      reader.choice("secondAttribute", attributes, NONE));
  constraint.relation = static_cast<int>(
      reader.choice("relation", Relations, 0));
  if (!readMultiplier(reader, constraint.multiplier))
    return false;
  constraint.constant = reader.number("constant", 0);
  const int64_t priority = reader.integer("priority", 1000);
  constraint.priority = static_cast<int>(priority);
  return constraint.firstAttribute != NONE && priority >= 1 &&
         priority <= 1000;
}

void setConstraint(resources::Object &object, const Constraint &constraint,
                   bool archived, const Legacy *legacy) {
  const Legacy same = {constraint.firstAttribute, constraint.secondAttribute,
                       constraint.symbol ? 0 : constraint.constant};
  if (!legacy)
    legacy = &same;
  object.setObject("NSFirstItem", constraint.first);
  object.setInteger("NSFirstAttributeV2", constraint.firstAttribute);
  object.setInteger("NSFirstAttribute", legacy->firstAttribute);
  if (constraint.relation)
    object.setInteger("NSRelation", constraint.relation);
  if (constraint.multiplier != 1)
    object.setNumber("NSMultiplier", constraint.multiplier);
  if (constraint.second)
    object.setObject("NSSecondItem", constraint.second);
  if (constraint.secondAttribute != NONE) {
    object.setInteger("NSSecondAttributeV2", constraint.secondAttribute);
    object.setInteger("NSSecondAttribute", legacy->secondAttribute);
  }
  if (constraint.symbol)
    object.setObject("NSSymbolicConstant", constraint.symbol);
  else if (constraint.constant != 0)
    object.setNumber("NSConstantV2", constraint.constant);
  if (legacy->constant != 0)
    object.setNumber("NSConstant", legacy->constant);
  object.setBoolean("NSShouldBeArchived", archived);
  if (constraint.priority != 1000)
    object.setInteger("NSPriority", constraint.priority);
}

} // namespace shared
