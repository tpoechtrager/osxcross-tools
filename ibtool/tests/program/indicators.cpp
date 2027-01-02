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

// Activity indicators in XIBs of iOS.

#include <string>

#include "harness/nib-query.h"
#include "harness/run.h"
#include "test-framework/test.h"

namespace {

// The objects of the NIB of one indicator with 'attributes' that are hidden.
size_t countHidden(const std::string &attributes) {
  ut::Context context(attributes);
  const harness::Result result = harness::compile(
      "x.xib",
      "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
      "<document type=\"com.apple.InterfaceBuilder3.CocoaTouch.XIB\" "
      "version=\"3.0\" toolsVersion=\"24128\" targetRuntime=\"iOS.CocoaTouch\" "
      "propertyAccessControl=\"none\" useAutolayout=\"YES\" "
      "useTraitCollections=\"YES\">" IOS_DEPENDENCIES "<objects>"
      "<placeholder placeholderIdentifier=\"IBFilesOwner\" id=\"-1\"/>"
      "<placeholder placeholderIdentifier=\"IBFirstResponder\" id=\"-2\"/>"
      "<activityIndicatorView id=\"a\" style=\"medium\" " +
          attributes +
          "><rect key=\"frame\" x=\"0.0\" y=\"0.0\" width=\"20\" "
          "height=\"20\"/></activityIndicatorView></objects></document>\n",
      {"--target-device", "iphone", "--minimum-deployment-target", "17.0"});
  REQUIRE(result.status == 0);
  const resources::NibArchive archive = harness::readNib("menu.nib");
  size_t count = 0;
  for (const resources::NibArchive::Object &object : archive.objects)
    for (const resources::NibArchive::Value &value : object.values)
      count += archive.keys[value.key] == "UIHidden";
  return count;
}

} // unnamed namespace

TEST("a stopped indicator that hides when it stops is hidden") {
  CHECK_EQ(countHidden("hidesWhenStopped=\"YES\""), 1u);
  CHECK_EQ(countHidden("hidesWhenStopped=\"YES\" animating=\"YES\""), 0u);
  CHECK_EQ(countHidden("hidden=\"YES\""), 0u);
  CHECK_EQ(countHidden("hidesWhenStopped=\"YES\" hidden=\"YES\""), 1u);
}
