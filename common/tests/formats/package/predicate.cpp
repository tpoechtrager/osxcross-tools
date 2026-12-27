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

#include "common/formats/package/predicate.h"

#include "test-framework/test.h"

namespace {

std::string format(const std::string &text) {
  std::string formatted;
  return package::formatPredicate(text, formatted) ? formatted : "refused";
}

} // unnamed namespace

// The expected strings are what productbuild of macOS 27 writes.
TEST("predicates are written as NSPredicate formats them") {
  CHECK_EQ(format("hw.ncpu>=2   AND hw.memsize > 1000000000"),
           "hw.ncpu >= 2 AND hw.memsize > 1000000000");
  CHECK_EQ(format("hw.ncpu = 2 || hw.ncpu <> 4"),
           "hw.ncpu == 2 OR hw.ncpu != 4");
  CHECK_EQ(format("(hw.ncpu > 1 AND hw.memsize > 2) OR hw.cputype == 7"),
           "(hw.ncpu > 1 AND hw.memsize > 2) OR hw.cputype == 7");
  CHECK_EQ(format("hw.ncpu > 1 and (hw.memsize > 2 or hw.cputype == 7)"),
           "hw.ncpu > 1 AND (hw.memsize > 2 OR hw.cputype == 7)");
  CHECK_EQ(format("(hw.a > 1 AND hw.b > 2) AND hw.c > 3"),
           "hw.a > 1 AND hw.b > 2 AND hw.c > 3");
  CHECK_EQ(format("((hw.a > 1))"), "hw.a > 1");
  CHECK_EQ(format("! (hw.ncpu > 1 or hw.ncpu < 1)"),
           "NOT (hw.ncpu > 1 OR hw.ncpu < 1)");
  CHECK_EQ(format("NOT hw.ncpu > 1"), "NOT hw.ncpu > 1");
  CHECK_EQ(format("not not hw.a == 1"), "hw.a == 1");
  CHECK_EQ(format("NOT NOT (a == 1 OR b == 2) AND c == 3"),
           "(a == 1 OR b == 2) AND c == 3");
  CHECK_EQ(format("hw.a == yes || hw.b == false"), "hw.a == 1 OR hw.b == 0");
  CHECK_EQ(format("hw.a == 2.50"), "hw.a == 2.5");
  CHECK_EQ(format("hw.a == 0.000"), "hw.a == 0");
  CHECK_EQ(format("version >= 2.0"), "version >= 2");
  CHECK_EQ(format("hw.a == -1"), "hw.a == -1");
  CHECK_EQ(format("hw.a =< 3 AND hw.b => 4 AND hw.c == 010"),
           "hw.a <= 3 AND hw.b >= 4 AND hw.c == 10");
  CHECK_EQ(format("hw.m == 'abc'"), "hw.m == \"abc\"");
  CHECK_EQ(format("hw.m == \"a \\\"q\\\" b\""), "hw.m == \"a \\\"q\\\" b\"");
  CHECK_EQ(format("hw.m like[cd] \"a*\" or hw.m endswith \"b\""),
           "hw.m LIKE[cd] \"a*\" OR hw.m ENDSWITH \"b\"");
  CHECK_EQ(format("hw.model IN {\"a\", \"b\"}"),
           "hw.model IN {\"a\", \"b\"}");
  CHECK_EQ(format("hw.a BETWEEN {1, 2}"), "hw.a BETWEEN {1, 2}");
  CHECK_EQ(format("1 < hw.ncpu"), "1 < hw.ncpu");
}

TEST("predicates that are not known are refused") {
  for (const char *text :
       {"", "((( nonsense", "hw.a", "hw.a == ", "hw.a == 1 hw.b",
        "hw.a == +5", "hw.m == 'it''s'", "hw.a == 2x", "hw.a + 1 == 2",
        "SUBQUERY(x, $y, 1) == 1", "hw.a == 1 AND", "hw.a == \"b"})
    CHECK_EQ(format(text), "refused");

  CHECK_EQ(format(std::string(100, '(') + "a == 1" + std::string(100, ')')),
           "refused");
}
