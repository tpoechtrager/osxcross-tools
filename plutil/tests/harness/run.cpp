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
 *  exception for OpenSSL; see plutil/COPYING.                          *
 ***********************************************************************/

#include "harness/run.h"

#include <sstream>

#include "program/program.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace harness {

Result runTool(const std::vector<std::string> &args,
               const std::string &input) {
  Result result;
  std::istringstream in(input);
  std::ostringstream out, err;
  result.status = program::run(args, in, out, err);
  result.out = out.str();
  result.err = err.str();
  return result;
}

std::string wrap(const std::string &body) {
  return "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
         "<!DOCTYPE plist PUBLIC \"-//Apple//DTD PLIST 1.0//EN\" "
         "\"http://www.apple.com/DTDs/PropertyList-1.0.dtd\">\n"
         "<plist version=\"1.0\">\n" +
         body + "</plist>\n";
}

std::string path(const std::string &name) { return ut::tmpDir() + "/" + name; }

std::string write(const std::string &name, const std::string &content) {
  const std::string file = path(name);
  REQUIRE(ut::writeFile(file, content));
  return file;
}

std::string read(const std::string &file) {
  std::string content;
  REQUIRE(ut::readFile(file, content));
  return content;
}

Result run(const std::vector<std::string> &args, const std::string &input) {
  return runTool(args, input);
}

std::string output(const std::vector<std::string> &args,
                   const std::string &input) {
  const Result result = run(args, input);
  CHECK_EQ(result.err, "");
  CHECK_EQ(result.status, 0);
  return result.out;
}

void checkFailure(const std::vector<std::string> &args,
                  const std::string &message, const std::string &input) {
  const Result result = run(args, input);
  CHECK_EQ(result.status, 1);
  CHECK_EQ(result.out, "");
  CHECK_EQ(result.err, message);
}

} // namespace harness
