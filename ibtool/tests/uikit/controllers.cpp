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

#include "harness/nib-query.h"
#include "nib/builder.h"
#include "nib/class-rules.h"
#include "test-framework/test.h"
#include "uikit/elements.h"
#include "uikit/storyboard.h"

TEST("the NIBs of a controller and of its view have no objects of each other") {
  document::Problems problems;
  document::Document document;
  REQUIRE(document.parse(
      util::toBytes(harness::readData("launch/safearea.storyboard")),
      problems));
  resources::ClassRules rules;
  std::string error;
  REQUIRE(rules.parse(nib::UIKitClassRules, nib::UIKitClassRuleCount, error));
  const document::Head head;
  const target::Target target;
  const nib::Frames frames;
  const nib::Pass pass = {document,        head,
                          target,          rules,
                          resources::NIB_UIKIT,
                          uikit::Elements, uikit::ElementCount,
                          problems,        frames};

  const document::Node &controller = *document.find("vc0-00-001");
  const document::Node &view = *document.find("vw0-00-001");
  const document::Node &image = *document.find("img-00-001");
  const document::Node &constraint = *document.find("con-00-001");
  uikit::Storyboard storyboard;
  REQUIRE(uikit::readStoryboard(document, problems, storyboard));
  const uikit::Archive *outer =
      storyboard.findArchive(uikit::Archive::CONTROLLER, 0);
  const uikit::Archive *inner =
      storyboard.findArchive(uikit::Archive::VIEW, 0);
  REQUIRE(outer && inner);
  nib::Builder first(pass, outer->part), second(pass, inner->part);

  CHECK(first.getObject(controller));
  CHECK(!first.getObject(view));
  CHECK(!first.getObject(image));
  CHECK(!first.getObject(constraint));
  CHECK(!second.getObject(controller));
  // An outlet can name a constraint.
  CHECK(second.getObject(constraint));
  CHECK(problems.empty());
}
