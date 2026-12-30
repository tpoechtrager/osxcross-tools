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

// ibtool/tools/make-class-rules.py refuses a reference directory that is not
// complete. The archives here are written by the tests.

#include <string>

#include "common/base/platform/platform.h"
#include "common/base/util/file.h"
#include "common/formats/resources/nib-archive.h"
#include "common/tests/harness/python.h"
#include "test-framework/files.h"
#include "test-framework/process.h"
#include "test-framework/test.h"

namespace {

const char *const Parts[] = {"pass1",   "pass2",       "pass3",
                             "pass4",   "targets",     "options/out",
                             "options/xib-menu/out"};

// The script, with a Python that can run it; ends the test as skipped if one
// of both is missing.
struct Generator {
  std::string python;
  std::string script;

  Generator()
      : python(harness::requirePython()),
        script(UT_COMMON_DIR "/../ibtool/tools/make-class-rules.py") {
    if (!util::isRegularFile(script))
      SKIP("no " + script);
    if (ut::runProcess({python, "-I", "-c", "import graphlib"}, {}).exitCode)
      SKIP("no graphlib (Python 3.9)");
  }

  ut::RunResult run() const {
    return ut::runProcess(
        {python, "-I", script, ut::tmpDir() + "/in", ut::tmpDir() + "/out"},
        {});
  }
};

// An archive with one object of the class and no values.
void writeArchive(const std::string &name, bool uikit) {
  resources::NibArchive archive;
  archive.classes.push_back({uikit ? "UIThing" : "NSThing", {}});
  archive.objects.push_back({0, {}});
  if (uikit)
    archive.trailer = util::toBytes(std::string("LNE\0", 4));
  util::Bytes data;
  std::string error;
  REQUIRE(resources::writeNibArchive(archive, data, error));
  REQUIRE(ut::writeFile(ut::tmpDir() + "/in/" + name, util::toString(data)));
}

void writeReference() {
  for (const char *part : Parts)
    REQUIRE(util::makeDirectories(ut::tmpDir() + "/in/" + part));
  writeArchive("pass1/a.nib", false);
  writeArchive("pass1/b.nib", true);
  REQUIRE(util::makeDirectories(ut::tmpDir() + "/out"));
}

// The files of the output directory are still the old ones.
void checkKept() {
  std::vector<std::string> names;
  REQUIRE(util::listDirectory(ut::tmpDir() + "/out", names));
  CHECK_EQ(names.size(), 1u);
  std::string text;
  REQUIRE(ut::readFile(ut::tmpDir() + "/out/class-rules-appkit.cpp", text));
  CHECK_EQ(text, "old");
}

void writeOldOutput() {
  REQUIRE(ut::writeFile(ut::tmpDir() + "/out/class-rules-appkit.cpp", "old"));
}

} // unnamed namespace

TEST("the generator writes both files for a complete reference") {
  const Generator generator;
  writeReference();
  const ut::RunResult result = generator.run();
  CHECK_EQ(result.exitCode, 0);
  CHECK_CONTAINS(result.err, "2 archives, 2 rules, 0 keys, 0 problems");
  CHECK(util::isRegularFile(ut::tmpDir() + "/out/class-rules-appkit.cpp"));
  CHECK(util::isRegularFile(ut::tmpDir() + "/out/class-rules-uikit.cpp"));
}

TEST("the generator refuses a missing folder") {
  const Generator generator;
  writeReference();
  writeOldOutput();
  ut::removeAll(ut::tmpDir() + "/in/targets");
  const ut::RunResult result = generator.run();
  CHECK(result.exitCode != 0);
  CHECK_CONTAINS(result.err, "no directory");
  checkKept();
}

TEST("the generator refuses a platform without rules") {
  const Generator generator;
  writeReference();
  writeOldOutput();
  ut::removeAll(ut::tmpDir() + "/in/pass1/b.nib");
  const ut::RunResult result = generator.run();
  CHECK(result.exitCode != 0);
  CHECK_CONTAINS(result.err, "no rules of UIKit");
  checkKept();
}

TEST("the generator refuses a folder that cannot be read") {
  const Generator generator;
  writeReference();
  writeOldOutput();
  const std::string folder = ut::tmpDir() + "/in/pass2";
  REQUIRE(platform::setMode(folder, 0));
  std::vector<std::string> names;
  if (util::listDirectory(folder, names))
    SKIP("permissions do not stop this user");
  const ut::RunResult result = generator.run();
  REQUIRE(platform::setMode(folder, 0700));
  CHECK(result.exitCode != 0);
  CHECK_CONTAINS(result.err, "PermissionError");
  checkKept();
}
