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

// Which elements a NIB has (nib/builder.h).

#include "common/base/util/bytes.h"
#include "document/reader.h"
#include "nib/builder.h"
#include "nib/class-rules.h"
#include "test-framework/test.h"

namespace {

// A controller with its view, which is in a NIB of its own.
const char *const Text =
    "<document><viewController id=\"c\"><view key=\"view\" id=\"v\">"
    "<view id=\"s\"/></view></viewController></document>";

resources::Object *create(document::Reader &, const nib::Element &element,
                          nib::Builder &builder) {
  return builder.getGraph().make(element.className, element.className);
}

const nib::Element Elements[] = {
    {"viewController", "NSObject", create, nullptr, nib::Anywhere, nullptr,
     nullptr},
    {"view", "NSObject", create, nullptr, nib::Anywhere, nullptr, nullptr},
};

} // unnamed namespace

TEST("a controller and its view are in two NIBs") {
  document::Problems problems;
  document::Document document;
  REQUIRE(document.parse(util::toBytes(Text), problems));

  resources::ClassRules rules;
  std::string error;
  REQUIRE(rules.parse(nib::AppKitClassRules, nib::AppKitClassRuleCount,
                      error));
  const document::Head head;
  const target::Target target;
  const nib::Frames frames;
  const nib::Pass pass = {document, head,     target,
                          rules,    resources::NIB_APPKIT,
                          Elements, 2,        problems,
                          frames};

  const document::Node &controller = *document.find("c");
  const document::Node &view = *document.find("v");
  const document::Node &subview = *document.find("s");
  const nib::Part outer = {{&controller}, {&view}};
  const nib::Part inner = {{&view}, {}};
  nib::Builder first(pass, outer), second(pass, inner);

  CHECK(first.compile(controller));
  // A reference over the border finds nothing, so whoever reads it refuses
  // the document.
  CHECK(!first.getObject(view));
  CHECK(!first.getObject(subview));
  CHECK(!first.compile(view));
  CHECK(!second.getObject(controller));
  CHECK(second.compile(view));
  CHECK(second.compile(subview));
  // The same node in two NIBs gives two objects.
  const nib::Part both = {{&view}, {}};
  nib::Builder third(pass, both);
  CHECK(third.getObject(view) != second.getObject(view));
  CHECK_EQ(first.getNodes().size(), 1u);
  CHECK_EQ(second.getNodes().size(), 2u);
  CHECK(problems.empty());
}
