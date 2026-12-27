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


// The header of a Swift module for all architectures (src/exec/swift.h).

#include <string>
#include <vector>

#include "exec/swift.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

std::string writeHeader(const std::string &arch) {
  const std::string path = ut::tmpDir() + "/" + arch + ".h";
  REQUIRE(ut::writeFile(path, "// " + arch + "\n"));
  return path;
}

} // unnamed namespace

// The text around the headers is that of Xcode 27.3.
TEST("the Swift headers of the architectures are merged") {
  std::string output, content, error;
  REQUIRE(exec::mergeSwiftHeaders(
      {"builtin-swiftHeaderTool", "-arch", "arm64", writeHeader("arm64"),
       "-arch", "x86_64", writeHeader("x86_64"), "-o", "/out.h"},
      output, content, error));
  CHECK_EQ(output, "/out.h");
  CHECK_EQ(content, "#if 0\n"
                    "#elif defined(__arm64__) && __arm64__\n"
                    "// arm64\n\n"
                    "#elif defined(__x86_64__) && __x86_64__\n"
                    "// x86_64\n\n"
                    "#else\n"
                    "#error unsupported Swift architecture\n"
                    "#endif\n");
}

TEST("the macros of the architectures in the merged Swift header") {
  std::string output, content, error;
  std::vector<std::string> args = {"builtin-swiftHeaderTool"};

  for (const char *arch : {"arm64", "arm64e", "armv7", "armv7s", "armv7k"}) {
    args.push_back("-arch");
    args.push_back(arch);
    args.push_back(writeHeader(arch));
  }

  args.push_back("-o");
  args.push_back("/out.h");
  REQUIRE(exec::mergeSwiftHeaders(args, output, content, error));

  for (const char *text :
       {"(__arm64e__) && __arm64e__\n// arm64e\n",
        "(__arm64__) && __arm64__\n// arm64\n",
        "(__ARM_ARCH_7A__) && __ARM_ARCH_7A__\n// armv7\n",
        "(__ARM_ARCH_7S__) && __ARM_ARCH_7S__\n// armv7s\n",
        "(__ARM_ARCH_7K__) && __ARM_ARCH_7K__\n// armv7k\n"})
    CHECK_CONTAINS(content, text);

  // clang defines both macros for arm64e.
  CHECK(content.find("__arm64e__") < content.find("__arm64__"));
}

TEST("errors of merging Swift headers") {
  std::string output, content, error;
  CHECK(!exec::mergeSwiftHeaders({"builtin-swiftHeaderTool", "-o", "/out.h"},
                                 output, content, error));
  CHECK_CONTAINS(error, "no header or output");
  CHECK(!exec::mergeSwiftHeaders({"builtin-swiftHeaderTool", "-arch", "arm64",
                                  ut::tmpDir() + "/none.h", "-o", "/out.h"},
                                 output, content, error));
  CHECK_CONTAINS(error, "/none.h");
}
