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

#include "common/base/util/standard-output.h"

#include <cstdio>
#include <iostream>
#include <string>

#include <fcntl.h>
#include <unistd.h>

#include "test-framework/files.h"
#include "test-framework/process.h"
#include "test-framework/test.h"

namespace {

// Lets the standard output and the standard error output go to files.
class Redirection {
public:
  explicit Redirection(const std::string &path)
      : errPath(ut::tmpDir() + "/err"), out(dup(1)), err(dup(2)) {
    std::cout.flush();
    fflush(stdout);
    redirect(path, 1);
    redirect(errPath, 2);
  }

  ~Redirection() { restore(); }

  // Returns what went to the standard error output.
  std::string restore() {
    if (out >= 0) {
      // Drops what could not be written.
      fflush(stdout);
      std::cout.clear();
      clearerr(stdout);
      dup2(out, 1);
      dup2(err, 2);
      close(out);
      close(err);
      out = -1;
    }

    std::string text;
    ut::readFile(errPath, text);
    return text;
  }

private:
  static void redirect(const std::string &path, int descriptor) {
    const int fd = open(path.c_str(), O_WRONLY | O_CREAT, 0600);
    dup2(fd, descriptor);
    close(fd);
  }

  const std::string errPath;
  int out, err;
};

} // unnamed namespace

TEST("output that arrives keeps the status") {
  const std::string path = ut::tmpDir() + "/out";
  Redirection redirection(path);
  std::cout << "a";
  printf("b");
  const int success = util::finishStandardOutput("tool", 0);
  const int failure = util::finishStandardOutput("tool", 3);
  const std::string err = redirection.restore();
  std::string text;
  REQUIRE(ut::readFile(path, text));
  CHECK_EQ(text, "ab");
  CHECK_EQ(success, 0);
  CHECK_EQ(failure, 3);
  CHECK_EQ(err, "");
}

TEST("output that is lost is an error") {
  // Linux and the BSDs have it. Every write to it fails.
  if (!ut::pathExists("/dev/full"))
    SKIP("no /dev/full");

  for (const bool early : {false, true}) {
    for (const bool stream : {false, true}) {
      ut::Context context(std::string(early ? "early " : "late ") +
                          (stream ? "cout" : "stdout"));
      Redirection redirection("/dev/full");

      if (stream)
        std::cout << "a";
      else
        printf("a");

      // The buffer is empty afterwards, but the output is lost.
      if (early)
        fflush(stdout);

      const int success = util::finishStandardOutput("tool", 0);
      const int failure = util::finishStandardOutput("tool", 3);
      const std::string err = redirection.restore();
      CHECK_EQ(success, 1);
      CHECK_EQ(failure, 3);
      CHECK_CONTAINS(err, "tool: cannot write the output\n");
    }
  }
}
