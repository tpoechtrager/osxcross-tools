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

#ifndef OSXCROSS_IBTOOL_SHARED_CONSTRAINTS_H
#define OSXCROSS_IBTOOL_SHARED_CONSTRAINTS_H

// What NSLayoutConstraint has on both platforms. The order of the constraints
// in an archive is each platform's.

#include "common/formats/resources/object-graph.h"
#include "document/reader.h"
#include "target/target.h"

namespace shared {

enum Attribute {
  NONE = 0,
  LEFT = 1,
  RIGHT = 2,
  TOP = 3,
  BOTTOM = 4,
  LEADING = 5,
  TRAILING = 6,
  WIDTH = 7,
  HEIGHT = 8,
  CENTER_X = 9,
  CENTER_Y = 10,
  BASELINE = 11,
  FIRST_BASELINE = 12,
  // Only iOS has these.
  LEFT_MARGIN = 13,
  RIGHT_MARGIN = 14,
  TOP_MARGIN = 15,
  BOTTOM_MARGIN = 16,
  LEADING_MARGIN = 17,
  TRAILING_MARGIN = 18,
  CENTER_X_WITHIN_MARGINS = 19,
  CENTER_Y_WITHIN_MARGINS = 20
};

// An NSLayoutConstraint with the usual values left out. 'second' may be null.
struct Constraint {
  resources::Object *first;
  Attribute firstAttribute;
  resources::Object *second;
  Attribute secondAttribute;
  int relation; // -1 at most, 0 equal, 1 at least
  double multiplier;
  double constant;
  int priority;
  // The name of a symbolic constant, which takes the place of 'constant';
  // or null.
  resources::Object *symbol;
};

// Whether Apple's ibtool writes all digits of a multiplier into a NIB, and not
// six of them. 'embedded': nib::Builder::isEmbedded().
bool keepsAllDigits(const target::Target &target, bool embedded);

// Reads everything but the items and the symbolic constant, with the names of
// attributes that 'attributes' has. False if the constraint is not supported;
// a refused multiplier is a problem already, the rest is the caller's.
// 'allDigits' is keepsAllDigits() of the NIB.
bool readConstraint(document::Reader &reader,
                    const document::Choice *attributes,
                    Constraint &constraint, bool allDigits);

// What the older keys NSFirstAttribute, NSSecondAttribute and NSConstant have
// where it is not what the newer ones have, as for the margins of iOS.
struct Legacy {
  Attribute firstAttribute, secondAttribute;
  double constant;
};

void setConstraint(resources::Object &object, const Constraint &constraint,
                   bool archived, const Legacy *legacy = nullptr);

} // namespace shared

#endif // OSXCROSS_IBTOOL_SHARED_CONSTRAINTS_H
