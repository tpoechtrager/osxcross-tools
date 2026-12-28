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

#include <cstdint>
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

TEST("macros without a plugin") {
  const std::string line =
      "a.swift:3:4: error: external macro implementation type "
      "'SwiftUIMacros.StateMacro' could not be found for macro 'State()'; "
      "plugin for module 'SwiftUIMacros' not found\n";
  const std::string errors = exec::getMissingMacroErrors(
      line + line + "error: plugin for module 'Own' not found\n");
  CHECK_EQ(errors,
           "error: the Swift toolchain has no plugin for the macros of 'Own'\n"
           "error: the Swift toolchain has no plugin for the macros of "
           "'SwiftUIMacros', which comes only with Xcode; @State is such a "
           "macro since the SDKs of version 27, but not in those of version "
           "26\n");
  CHECK_EQ(exec::getMissingMacroErrors("error: plugin for module 'Own"), "");
  CHECK_EQ(exec::getMissingMacroErrors("error: no such module 'Own'\n"), "");
}

TEST("the libraries of the Swift runtime that a file loads from @rpath") {
  // A 64-bit Mach-O file of arm64 with the load commands of the libraries.
  const auto write = [](const std::vector<std::string> &libraries) {
    std::vector<uint8_t> commands;
    const auto put = [](std::vector<uint8_t> &bytes, uint32_t value) {
      for (int shift = 0; shift < 32; shift += 8)
        bytes.push_back(static_cast<uint8_t>(value >> shift));
    };

    for (const std::string &library : libraries) {
      // LC_LOAD_WEAK_DYLIB: the name follows the 24 bytes of the command.
      const uint32_t size =
          static_cast<uint32_t>(24 + library.size() / 8 * 8 + 8);
      const size_t start = commands.size();

      for (const uint32_t field : {0x80000018u, size, 24u, 0u, 0u, 0u})
        put(commands, field);

      commands.insert(commands.end(), library.begin(), library.end());
      commands.resize(start + size);
    }

    std::vector<uint8_t> file;

    // MH_MAGIC_64, arm64, MH_EXECUTE.
    for (const uint32_t field :
         {0xfeedfacfu, 0x100000cu, 0u, 2u,
          static_cast<uint32_t>(libraries.size()),
          static_cast<uint32_t>(commands.size()), 0u, 0u})
      put(file, field);

    file.insert(file.end(), commands.begin(), commands.end());
    const std::string path = ut::tmpDir() + "/linked";
    REQUIRE(ut::writeFile(path, std::string(file.begin(), file.end())));
    return path;
  };

  std::string path = write({"/usr/lib/swift/libswiftCore.dylib",
                            "@rpath/libFoo.dylib",
                            "@rpath/libswift_Concurrency.dylib",
                            "@rpath/libswiftCompatibilitySpan.dylib"});
  CHECK_EQ(exec::getSwiftRuntimeWarnings(path),
           "warning: " + path + " loads @rpath/libswift_Concurrency.dylib, "
           "which xc-project-build does not embed into the product; only "
           "macOS 12, iOS 15 and later systems have it\n"
           "warning: " + path + " loads @rpath/libswiftCompatibilitySpan.dylib"
           ", which xc-project-build does not embed into the product\n");

  path = write({"/usr/lib/swift/libswift_Concurrency.dylib"});
  CHECK_EQ(exec::getSwiftRuntimeWarnings(path), "");
  REQUIRE(ut::writeFile(path, "object\n"));
  CHECK_EQ(exec::getSwiftRuntimeWarnings(path), "");
}
