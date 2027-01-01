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

#ifndef OSXCROSS_IBTOOL_TESTS_PROGRAM_CHANGES_H
#define OSXCROSS_IBTOOL_TESTS_PROGRAM_CHANGES_H

// The attributes that the test with changed input knows, in changes-*.cpp.

#include <vector>

// Stands for removing the attribute.
const char *const Removed = nullptr;
// There is only one valid value.
const char *const NoOther = "";
// Of translatesAutoresizingMaskIntoConstraints in documents of iOS: removing it
// changes the output only of a view that is at the top, arranged by a stack
// view or named by a constraint, and nothing of the others.
const char *const RemovedIfLaidOut = "removed if laid out";

// For the reference of a mask: another element that the mask can name.
const char *const OtherInMask = "another of the mask";

struct Attribute {
  const char *element, *attribute;
  // A value that has to be refused; null if every text is valid.
  const char *wrong;
  // Another valid value, or Removed, NoOther, RemovedIfLaidOut or
  // OtherInMask.
  const char *other;
};

// The second exception list of the plan (only one value is supported) are the
// rows with NoOther.
extern const std::vector<Attribute> IosAttributes;
extern const std::vector<Attribute> DocumentAttributes;
extern const std::vector<Attribute> MenuAttributes;
extern const std::vector<Attribute> ViewAttributes;
extern const std::vector<Attribute> ControlAttributes;
extern const std::vector<Attribute> ConstraintAttributes;
extern const std::vector<Attribute> StackViewAttributes;
extern const std::vector<Attribute> TableAttributes;
// Of any element of macOS that the others have no row for.
extern const std::vector<Attribute> AnyViewAttributes;

#endif // OSXCROSS_IBTOOL_TESTS_PROGRAM_CHANGES_H
