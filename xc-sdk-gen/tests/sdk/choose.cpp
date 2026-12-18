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
 *  exception for OpenSSL; see xc-sdk-gen/COPYING.                     *
 ***********************************************************************/

#include "sdk/choose.h"

#include <algorithm>

#include <cstdio>

#include "test-framework/test.h"

namespace {

typedef std::vector<std::string> Names;
typedef std::vector<std::pair<std::string, std::string> > Links;

// "name=physical" for each choice.
std::string show(const std::vector<sdk::SdkChoice> &choices) {
  std::string text;

  for (const sdk::SdkChoice &choice : choices)
    text += choice.name + "=" + choice.physical + " ";

  return text;
}

} // unnamed namespace

TEST("the alias with the most version components names the SDK") {
  Names directories = {"MacOSX.sdk"};
  Links links = {{"MacOSX27.3.sdk", "MacOSX.sdk"},
                 {"MacOSX27.sdk", "MacOSX.sdk"}};
  CHECK_EQ(show(sdk::chooseSdks("MacOSX", directories, links)),
           "MacOSX27.3.sdk=MacOSX.sdk ");

  // The order of the links does not matter.
  std::reverse(links.begin(), links.end());
  CHECK_EQ(show(sdk::chooseSdks("MacOSX", directories, links)),
           "MacOSX27.3.sdk=MacOSX.sdk ");

  directories = {"iPhoneOS.sdk"};
  links = {{"iPhoneOS27.3.sdk", "iPhoneOS.sdk"}};
  CHECK_EQ(show(sdk::chooseSdks("iPhoneOS", directories, links)),
           "iPhoneOS27.3.sdk=iPhoneOS.sdk ");
}

TEST("a name without a version is not an SDK, a directory without alias is") {
  // MacOSX.sdk alone: no digit after the prefix.
  CHECK_EQ(show(sdk::chooseSdks("MacOSX", {"MacOSX.sdk"}, Links())), "");

  // A directory that has its version in its name needs no link (Xcode 8).
  CHECK_EQ(show(sdk::chooseSdks("MacOSX", {"MacOSX10.12.sdk"}, Links())),
           "MacOSX10.12.sdk=MacOSX10.12.sdk ");
  CHECK_EQ(show(sdk::chooseSdks("MacOSX", {"MacOSX10.12.sdk", "MacOSX.sdk"},
                                {{"MacOSX.sdk", "MacOSX10.12.sdk"}})),
           "MacOSX10.12.sdk=MacOSX10.12.sdk ");
}

TEST("links to links, links with a path, links that lead nowhere") {
  Names directories = {"MacOSX10.14.sdk"};
  Links links = {{"MacOSX.sdk", "MacOSX10.14.sdk"},
                 {"MacOSX10.sdk", "MacOSX.sdk"},
                 {"MacOSX10.14.1.sdk", "./MacOSX10.14.sdk"},
                 {"MacOSX10.9.sdk", "../SDKs/MacOSX10.14.sdk"},
                 {"MacOSX10.8.sdk", "nowhere.sdk"},
                 {"MacOSX10.7.sdk", "/elsewhere/MacOSX10.14.sdk"},
                 {"MacOSX10.6.sdk", "../MacOSX10.14.sdk"},
                 {"MacOSX10.5.sdk", "MacOSX10.5.sdk"}};
  CHECK_EQ(show(sdk::chooseSdks("MacOSX", directories, links)),
           "MacOSX10.14.1.sdk=MacOSX10.14.sdk ");
}

TEST("each physical directory is one SDK, in the order of the first name") {
  Names directories = {"MacOSX.sdk", "MacOSX10.15.sdk"};
  Links links = {{"MacOSX27.3.sdk", "MacOSX.sdk"}};
  // MacOSX10.15.sdk is its own SDK. Names are sorted by bytes: "MacOSX10.15"
  // comes before "MacOSX27.3".
  CHECK_EQ(show(sdk::chooseSdks("MacOSX", directories, links)),
           "MacOSX10.15.sdk=MacOSX10.15.sdk MacOSX27.3.sdk=MacOSX.sdk ");
}

TEST("names with Patch in them are skipped") {
  Names directories = {"MacOSX10.14.sdk", "MacOSX10.14.Patch.sdk"};
  Links links = {{"MacOSX10.14.2.PatchOnly.sdk", "MacOSX10.14.sdk"}};
  CHECK_EQ(show(sdk::chooseSdks("MacOSX", directories, links)),
           "MacOSX10.14.sdk=MacOSX10.14.sdk ");
}

TEST("the prefixes MacOS and MacOSX are both read for macOS") {
  Names directories = {"MacOSX10.4u.sdk"};
  Links links = {{"MacOS10.4.sdk", "MacOSX10.4u.sdk"}};
  // MacOS10.4: after "MacOS" comes "10.4", one dot; MacOSX10.4u: one dot.
  // The first name stays on a tie, and the names of the MacOS prefix come
  // first.
  CHECK_EQ(show(sdk::chooseSdks("MacOSX", directories, links)),
           "MacOS10.4.sdk=MacOSX10.4u.sdk ");

  // Other platforms read only their own prefix.
  CHECK_EQ(show(sdk::chooseSdks("iPhoneOS", {"MacOSX10.4u.sdk"}, links)), "");
  CHECK_EQ(show(sdk::chooseSdks("iPhoneSimulator", {"iPhoneOS14.sdk"},
                                Links())),
           "");
}

TEST("only a digit after the prefix counts") {
  CHECK_EQ(show(sdk::chooseSdks("iPhoneOS", {"iPhoneOSX.sdk", "iPhoneOS.sdk",
                                             "iPhoneOS1.sdk"},
                                Links())),
           "iPhoneOS1.sdk=iPhoneOS1.sdk ");
  CHECK_EQ(show(sdk::chooseSdks("iPhoneOS", {"iPhoneOS14", "iPhoneOS14.sdkx",
                                             "XiPhoneOS14.sdk"},
                                Links())),
           "");
}

TEST("sdkPrefixes") {
  CHECK_EQ(sdk::sdkPrefixes("MacOSX").size(), 2u);
  CHECK_EQ(sdk::sdkPrefixes("MacOSX")[0], "MacOS");
  CHECK_EQ(sdk::sdkPrefixes("MacOSX")[1], "MacOSX");
  CHECK_EQ(sdk::sdkPrefixes("XROS").size(), 1u);
  CHECK_EQ(sdk::sdkPrefixes("XROS")[0], "XROS");
}

TEST("a chain of 16 links leads to a directory, one of 17 does not") {
  for (int length : {1, 2, 3, 16, 17}) {
    ut::Context context(std::to_string(length) + " links");
    Names directories = {"MacOSX.sdk"};
    Links links;

    for (int i = 1; i <= length; i++) {
      char name[32], target[32];
      snprintf(name, sizeof(name), "MacOSX10.%02d.sdk", i);
      snprintf(target, sizeof(target), "MacOSX10.%02d.sdk", i + 1);
      links.push_back(std::make_pair(std::string(name),
                                     i == length ? std::string("MacOSX.sdk")
                                                 : std::string(target)));
    }

    // The first link that leads to the directory gives the name: the others
    // have as many version components, and the first of them wins.
    const char *want = length <= 16 ? "MacOSX10.01.sdk=MacOSX.sdk "
                                    : "MacOSX10.02.sdk=MacOSX.sdk ";
    CHECK_EQ(show(sdk::chooseSdks("MacOSX", directories, links)), want);
  }
}
