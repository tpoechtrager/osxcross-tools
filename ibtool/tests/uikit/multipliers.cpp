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

// The digits of the multiplier of a constraint, on both platforms.

#include <string>

#include "harness/compare.h"
#include "harness/nib-query.h"
#include "harness/run.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

// Compiles tests/data/<path> for the target and compares with Apple's output.
void compare(const std::string &path, const char *device,
             const char *target) {
  const size_t dot = path.rfind('.');
  const std::string extension = path.substr(dot + 1);
  const std::string reference =
      path.substr(0, dot) + "-" + extension + "@" + target + ".txt";
  ut::Context context(reference);
  const std::string input =
      ut::tmpDir() + "/in/Base.lproj/" + path.substr(path.find('/') + 1);
  const std::string output = ut::tmpDir() + "/" + reference + "/Base.lproj";
  REQUIRE(ut::writeFile(input, harness::readData(path.c_str())));
  REQUIRE(ut::writeFile(output + "/.keep", ""));
  ut::removeAll(output + "/.keep");

  const bool storyboard = extension == "storyboard";
  const harness::Result result = harness::runTool(
      {"--module", "App", "--target-device", device,
       "--minimum-deployment-target", target,
       storyboard ? "--compilation-directory" : "--compile",
       storyboard ? output : output + "/menu.nib", input});
  CHECK_EQ(result.status, 0);
  std::string text;
  REQUIRE(harness::writeProductsText(output, text, /*reference=*/false));
  CHECK_EQ(text, harness::readData(reference.c_str()));
}

} // unnamed namespace

// All digits are in a XIB from iOS 17.0 and macOS 15.0 on; storyboards have
// six for every target.
TEST("multipliers of iOS give Apple's digits") {
  for (const char *path : {"ios/multipliers.xib", "ios/multipliers.storyboard"})
    for (const char *target : {"16.4", "17.0"})
      compare(path, "iphone", target);
}

TEST("multipliers of macOS give Apple's digits") {
  for (const char *path :
       {"windows/multipliers.xib", "windows/multipliers.storyboard"})
    for (const char *target : {"14.7", "15.0"})
      compare(path, "mac", target);
}

// Apple's ibtool ignores a multiplier with a number that starts with the
// period.
TEST("a multiplier that starts with the period is refused") {
  struct Platform {
    const char *path, *device, *target;
  };
  for (const Platform &platform :
       {Platform{"ios/multipliers.xib", "iphone", "17.0"},
        Platform{"windows/multipliers.xib", "mac", "15.0"}})
    for (const char *value : {".5", "1:.5"}) {
      std::string text = harness::readData(platform.path);
      const std::string whole = "multiplier=\"5.\"";
      const size_t at = text.find(whole);
      REQUIRE(at != std::string::npos);
      text.replace(at, whole.size(),
                   "multiplier=\"" + std::string(value) + "\"");
      const harness::Result result = harness::compile(
          "x.xib", text,
          {"--target-device", platform.device, "--minimum-deployment-target",
           platform.target});
      ut::Context context(result.out);
      CHECK_EQ(result.status, 1);
      CHECK_CONTAINS(result.out, "\"multiplier\"");
    }
}
