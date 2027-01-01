/***********************************************************************
 *  OSXCross tools                                                     *
 *  Copyright (C) 2027 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see ibtool/COPYING.                         *
 ***********************************************************************/

// Number formatters: what is refused, as the output depends on the machine or
// was not measured.

#include <string>

#include "harness/nib-query.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

using harness::change;
using harness::compile;
using harness::readData;

namespace {

struct Case {
  const char *from, *to, *message;
};

void check(const std::vector<Case> &cases) {
  const std::string document = readData("windows/formatters.xib");
  for (const Case &test : cases) {
    ut::Context context(test.to);
    const harness::Result result =
        compile("formatters.xib", change(document, test.from, test.to),
                {"--minimum-deployment-target", "14.0"});
    CHECK_EQ(result.status, 1);
    CHECK_CONTAINS(result.out, test.message);
  }
}

} // unnamed namespace

TEST("number formatters that were not measured are refused") {
  // The first formatter: default10_4 with a title of "7" and limits 0 and 59.
  const char *const first = "formatterBehavior=\"default10_4\" "
                            "usesGroupingSeparator=\"NO\" "
                            "groupingSize=\"0\" "
                            "minimumIntegerDigits=\"0\" "
                            "maximumIntegerDigits=\"42\"";
  check({
      // Apple's ibtool does not finish without a behavior.
      {"formatterBehavior=\"default10_4\" ", "", "of this behavior"},
      {"\"default10_4\"", "\"10_0\"", "of this behavior"},
      {first,
       "formatterBehavior=\"default10_4\" numberStyle=\"percent\"",
       "numberStyle"},
      {"groupingSize=\"0\"", "groupingSize=\"3\"", "groupingSize"},
      {"minimumIntegerDigits=\"0\"", "minimumIntegerDigits=\"2\"",
       "minimumIntegerDigits"},
      {"maximumIntegerDigits=\"42\"", "maximumIntegerDigits=\"4\"",
       "maximumIntegerDigits"},
      {"minimumFractionDigits=\"2\" maximumFractionDigits=\"2\"",
       "minimumFractionDigits=\"1\" maximumFractionDigits=\"2\"",
       "these fraction digits"},
      {"decimalSeparator=\".\"", "decimalSeparator=\"'\"",
       "decimalSeparator"},
      {"positiveFormat=\"#,##1\"", "positiveFormat=\"0.00\"",
       "positiveFormat"},
      {"<integer key=\"roundingIncrement\" value=\"1\"/>",
       "<integer key=\"roundingIncrement\" value=\"5\"/>",
       "this rounding increment"},
      // A title that is no number as Apple's ibtool writes it.
      {"title=\"7\"", "title=\"07\"", "title"},
      {"title=\"7\"", "title=\"7.5\"", "title"},
      // The separators of the Mac.
      {"title=\"7\" ", "", "without a title"},
      // Beyond the maximum.
      {"title=\"7\"", "title=\"60\"", "title"},
      // Counts that no pattern can be made of.
      {"maximumIntegerDigits=\"42\"", "maximumIntegerDigits=\"-1\"",
       "maximumIntegerDigits"},
      {"maximumIntegerDigits=\"42\"", "maximumIntegerDigits=\"0\"",
       "maximumIntegerDigits"},
      {"minimumIntegerDigits=\"0\" maximumIntegerDigits=\"42\"",
       "minimumIntegerDigits=\"99999999999\"", "minimumIntegerDigits"},
      // Limits without a value.
      {"<real key=\"maximum\" value=\"59\"/>",
       "<integer key=\"maximum\"/>", "a limit without a value"},
      {"<real key=\"minimum\" value=\"0.0\"/>", "<real key=\"minimum\"/>",
       "a limit without a value"},
      // Words that are numbers, also with spaces around them.
      {"title=\"Text Cell\"", "title=\" NaN \"", "title"},
      {"title=\"Text Cell\"", "title=\"Infinity \"", "title"},
  });
}
