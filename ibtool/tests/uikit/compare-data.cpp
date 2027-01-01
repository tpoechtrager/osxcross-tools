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

#include "compare-data.h"

#include "harness/compare.h"
#include "harness/nib-query.h"
#include "harness/run.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

void compareData(const std::string &path, const char *device,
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
