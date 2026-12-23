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

#ifndef OSXCROSS_COMMON_BASE_UTIL_REGEX_H
#define OSXCROSS_COMMON_BASE_UTIL_REGEX_H

// POSIX extended regular expressions with the behavior of the regcomp()
// and regexec() of macOS, which Apple's codesign uses for the rules of
// CodeResources (REG_EXTENDED | REG_NOSUB). The system functions differ
// between systems, glibc's need much memory for some patterns and MinGW
// has none, so the rules are matched here.
//
// A pattern is matched bytewise, in the C locale and case-sensitive, and
// anywhere in the text unless it is anchored with "^" or "$". The syntax
// is that of macOS in these details:
//
//   - "\c" is the character c, for every c; "\w", "\b", "\<" and "\1" have
//     no special meaning. A "\" at the end is an error.
//   - "*", "+", "?" and "{n}", "{n,}", "{n,m}" (255 at most) follow an
//     atom. They are an error at the start of a pattern, a group or an
//     alternative, after "^" or "$", and after another repetition. A "{"
//     that is not followed by a digit stands for itself, as a "}" does.
//   - An alternative must not be empty, but "()" is a group.
//   - An unmatched ")" stands for itself; an unmatched "(" is an error.
//   - "^" and "$" are anchors wherever they are; they match only at the
//     start and at the end of the text.
//   - Bracket expressions have ranges, "[:class:]", "[.x.]" and "[=x=]"
//     with a single character or a name of POSIX such as "hyphen"; the
//     backslash is an ordinary character in them.
//   - "[[:<:]]" and "[[:>:]]" match at the start and at the end of a word,
//     which has letters, digits and "_".
//
// macOS has results that look like bugs of its matcher. These are copied:
// "*", "?" and "{0,}" after a group that can be empty and has an assertion
// need one match of the group, so "(^)*y" matches only "y" at the start.
// These are not: after an alternative of assertions only, such as in "^$|b*"
// or "[[:<:]]|c*", macOS ignores the empty matches of the later alternatives,
// and "(^|$)$" does not match "a". Patterns of CodeResources do not have
// them.
//
// The text is searched in time proportional to the product of its length
// and the size of the pattern, without backtracking.

#include <bitset>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace util {

// The steps of a compiled pattern (see regex.cpp).
enum RegexOp {
  REGEX_CHAR,
  REGEX_ANY,
  REGEX_SET,
  REGEX_SPLIT,
  REGEX_JUMP,
  REGEX_LINE_START,
  REGEX_LINE_END,
  REGEX_WORD_START,
  REGEX_WORD_END,
  REGEX_MATCH
};

struct RegexStep {
  RegexOp op;
  uint32_t x; // the byte or the index of the set; the target of a jump
  uint32_t y; // the second target of a split
};

class Regex {
public:
  // The limit of a pattern: about two for each of its parts, once the
  // repetitions are written out.
  static constexpr size_t DefaultBudget = 1 << 21;

  // The patterns that Apple accepts are accepted, except those that need
  // more than the budget or that nest more than 512 groups. False for an
  // invalid pattern.
  bool compile(const std::string &pattern);

  // Takes what the pattern needs from 'budget', so that a limit can apply
  // to several patterns together.
  bool compile(const std::string &pattern, size_t &budget);

  // True if the pattern matches anywhere in the text.
  bool search(const std::string &text) const;

private:
  std::vector<RegexStep> program;
  std::vector<std::bitset<256>> sets;
};

} // namespace util

#endif // OSXCROSS_COMMON_BASE_UTIL_REGEX_H
