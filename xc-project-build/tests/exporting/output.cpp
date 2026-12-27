/***********************************************************************
 *  OSXCross xc-project-build                                          *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see xc-project-build/COPYING.               *
 ***********************************************************************/

// publish() with a rename() that fails.

#include <cerrno>
#include <cstdio>
#include <string>

#include "common/base/util/file.h"
#include "exporting/output.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

struct Fixture {
  Fixture()
      : from(ut::tmpDir() + "/from"), to(ut::tmpDir() + "/to"),
        backup(ut::tmpDir() + "/backup") {
    REQUIRE(ut::makeDirs(backup));

    for (const char *name : {"a", "b"}) {
      REQUIRE(ut::writeFile(from + "/" + name, "new"));
      REQUIRE(ut::writeFile(to + "/" + name, "old"));
    }
  }

  // Publishes with the calls of rename() numbered in 'failures' failing.
  bool publish(const std::string &failures) {
    int call = 0;
    return exporting::publish(
        from, to, backup, keepBackup, error,
        [&](const char *source, const char *target) {
          if (failures.find(std::to_string(++call)) == std::string::npos)
            return ::rename(source, target);

          errno = EACCES;
          return -1;
        });
  }

  std::string read(const std::string &path) {
    std::string text;
    REQUIRE(ut::readFile(path, text));
    return text;
  }

  std::string from, to, backup, error;
  bool keepBackup = false;
};

} // unnamed namespace

TEST("a publication that fails halfway is undone") {
  Fixture f;
  // Saving and moving "a" works, saving "b" does not.
  CHECK(!f.publish("3"));
  CHECK(!f.keepBackup);
  CHECK_EQ(f.read(f.to + "/a"), "old");
  CHECK_EQ(f.read(f.to + "/b"), "old");
}

TEST("a backup that cannot be restored is kept") {
  Fixture f;
  // As above, and then "a" cannot be moved back.
  CHECK(!f.publish("34"));
  CHECK(f.keepBackup);
  CHECK_CONTAINS(f.error, "could not be restored");
  CHECK_EQ(f.read(f.backup + "/a"), "old");
}
