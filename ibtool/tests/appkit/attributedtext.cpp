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

// The attributed text of a text view: what is refused, as it was not measured.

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

} // unnamed namespace

TEST("attributed texts that were not measured are refused") {
  const std::string document = readData("windows/attributedtext.xib");
  std::string words;
  for (int i = 0; i < 110; ++i)
    words += "&amp;&amp;&amp;&amp;&amp;&amp;&amp;&amp; ";
  const Case cases[] = {
      // A character that Helvetica may not have.
      {"A first line", "A first \xf0\x9f\x98\x80", "characters"},
      {"size=\"12\" name=\"Helvetica\"", "size=\"13\" name=\"Helvetica\"",
       "a font that was not measured"},
      {"metaFont=\"systemSemibold\"", "metaFont=\"system\"",
       "a font that was not measured"},
      {"name=\"linkColor\" catalog=\"System\" colorSpace=\"catalog\"",
       "white=\"0\" alpha=\"1\" colorSpace=\"calibratedWhite\"",
       "a color that is not a named one"},
      {"lineBreakMode=\"wordWrapping\"", "lineBreakMode=\"clipping\"",
       "lineBreakMode"},
      // Two styles in one paragraph.
      {"alignment=\"center\"", "alignment=\"left\"", "paragraph style"},
      // More lines than the view surely holds, which makes it higher.
      {"A first line\n",
       "A first line\n\n\n\n\n\n\n\n\n\n\n\n\n\n\n\n\n\n\n\n",
       "may not fit"},
      // "&" is wider than most characters, so these take more lines.
      {"A first line\n", words.c_str(), "may not fit"},
      // A word that may be longer than a line, which can also break after a
      // character in it.
      {"A first line\n",
       "a-first-line-a-first-line-a-first-line-a-first-line-a-first-line-a-"
       "first-line-a-first-line-a-first-line-a-first-line-a-first-line\n",
       "may not fit"},
  };
  for (const Case &test : cases) {
    ut::Context context(test.to);
    const harness::Result result =
        compile("text.xib", change(document, test.from, test.to),
                {"--minimum-deployment-target", "14.0"});
    CHECK_EQ(result.status, 1);
    CHECK_CONTAINS(result.out, test.message);
  }
}
