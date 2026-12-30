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

// Publisher (base/util/publisher.h). The programs of actool test its messages
// through the command line.

#include <string>

#include "common/base/util/publisher.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

std::string path(const std::string &name) { return ut::tmpDir() + "/" + name; }

} // unnamed namespace

TEST("a file that cannot be renamed leaves none of the others") {
  util::Publisher publisher({}, {}, "a catalog");
  publisher.setBeforeCommit(
      [] { REQUIRE(ut::makeDirs(path("second/in the way"))); });
  std::string error;
  CHECK(!publisher.publish({{path("first"), {1}}, {path("second"), {2}}},
                           error));
  CHECK_CONTAINS(error, "cannot write \"" + path("second") + "\": ");
  CHECK(!ut::pathExists(path("first")));
}

TEST("errors name the protected folders") {
  REQUIRE(ut::makeDirs(path("catalog")));
  const util::Publisher publisher({path("catalog")}, {}, "a catalog");
  std::string error;
  CHECK(!publisher.publish({{path("catalog/out"), {1}}}, error));
  CHECK_EQ(error, "the output \"" + path("catalog/out") +
                      "\" is an input or inside of a catalog");
  CHECK(!ut::pathExists(path("catalog/out")));
}

TEST("two outputs cannot be one file") {
  const util::Publisher publisher({}, {}, "a catalog");
  std::string error;
  CHECK(!publisher.checkDistinct({path("a"), path("a")}, error));
  CHECK_EQ(error, "two outputs are the file \"" + path("a") + "\"");
  CHECK(publisher.checkDistinct({"/dev/null", "/dev/null", path("a")}, error));
}
