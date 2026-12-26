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
 *  exception for OpenSSL; see common/COPYING.                         *
 ***********************************************************************/

#ifndef OSXCROSS_COMMON_FORMATS_PACKAGE_PREDICATE_H
#define OSXCROSS_COMMON_FORMATS_PACKAGE_PREDICATE_H

// The predicates that a Distribution has for hardware requirements. Apple's
// tools read them with NSPredicate and write them in its form.

#include <string>

namespace package {

// Writes 'text' as NSPredicate formats it. Comparisons of key paths, numbers,
// strings, booleans and lists of them, the operators of the comparisons with
// their modifiers, AND, OR, NOT and parentheses are known. False for anything
// else, such as arithmetic, functions and subqueries; nothing is evaluated.
bool formatPredicate(const std::string &text, std::string &formatted);

} // namespace package

#endif // OSXCROSS_COMMON_FORMATS_PACKAGE_PREDICATE_H
