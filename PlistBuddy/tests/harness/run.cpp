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
 *  exception for OpenSSL; see PlistBuddy/COPYING.                     *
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

Run runCommands(const std::vector<std::string> &commands,
                const std::string &content) {
  const std::string file = write("list.plist", content);
  std::vector<std::string> args;

  for (const std::string &command : commands)
    args.insert(args.end(), {"-c", command});

  args.push_back(file);
  const Result result = runTool(args);
  Run run;
  run.status = result.status;
  run.out = result.out;
  run.err = result.err;
  run.file = read(file);
  return run;
}

} // namespace harness
