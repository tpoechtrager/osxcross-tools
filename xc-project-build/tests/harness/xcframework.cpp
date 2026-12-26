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

#include "harness/xcframework.h"

#include "harness/program.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace harness {
namespace {

void add32(std::string &out, uint32_t value) {
  for (int shift = 0; shift < 32; shift += 8)
    out += static_cast<char>(value >> shift & 0xff);
}

void addBig32(std::string &out, uint32_t value) {
  for (int shift = 24; shift >= 0; shift -= 8)
    out += static_cast<char>(value >> shift & 0xff);
}

// A universal file of two files.
std::string universal(const std::string &first, uint32_t firstCPU,
                      const std::string &second, uint32_t secondCPU) {
  std::string out;

  for (uint32_t value : {0xcafebabeu, 2u, firstCPU, 3u, 4096u,
                         static_cast<uint32_t>(first.size()), 12u, secondCPU,
                         0u, 8192u, static_cast<uint32_t>(second.size()), 12u})
    addBig32(out, value);

  out.resize(4096);
  out += first;
  out.resize(8192);
  return out + second;
}

} // unnamed namespace

// A 64-bit Mach-O file that has only LC_BUILD_VERSION.
std::string makeMachO(uint32_t cpu, uint32_t platform, uint32_t type) {
  std::string out;

  for (uint32_t value :
       {0xfeedfacfu, cpu, cpu == CPUX8664 ? 3u : 0u, type, 1u, 24u, 0u, 0u})
    add32(out, value);

  for (uint32_t value : {0x32u, 24u, platform, 0x000c0000u, 0x001a0000u, 0u})
    add32(out, value);

  return out;
}

// A static library with one object for each file.
std::string makeArchive(const std::vector<std::string> &objects) {
  std::string out = "!<arch>\n";

  for (size_t i = 0; i < objects.size(); ++i) {
    const std::string name = "o" + std::to_string(i) + ".o";
    const std::string size = std::to_string(objects[i].size());
    out += name + std::string(16 - name.size(), ' ');
    out += "0           0     0     100644  ";
    out += size + std::string(10 - size.size(), ' ') + "`\n" + objects[i];
  }

  return out;
}

std::string makeLibrary(uint32_t cpu, uint32_t platform) {
  return makeArchive({makeMachO(cpu, platform)});
}

std::string xcDir() { return ut::tmpDir() + "/xc"; }

ut::RunResult createXCFramework(const std::vector<std::string> &args) {
  std::vector<std::string> all = {"-create-xcframework"};
  all.insert(all.end(), args.begin(), args.end());
  REQUIRE(ut::makeDirs(xcDir()));
  return harness::runProgram(all, xcDir());
}

void writeInput(const std::string &path, const std::string &content) {
  REQUIRE(ut::writeFile(xcDir() + "/" + path, content));
}

// The libraries of the test: macOS (universal), iOS and the simulator, as
// static libraries, dylibs and frameworks.
void writeLibraries() {
  writeInput("mac/libGreet.a", universal(makeLibrary(CPUARM64, 1), CPUARM64,
                                         makeLibrary(CPUX8664, 1), CPUX8664));
  writeInput("ios/libGreet.a", makeLibrary(CPUARM64, 2));
  writeInput("sim/libGreet.a", makeLibrary(CPUARM64, 7));
  writeInput("headers/greet.h", "int greet(void);\n");
  writeInput("dylib-mac/libPlain.dylib", makeMachO(CPUARM64, 1, FileDylib));
  writeInput("dylib-ios/libPlain.dylib", makeMachO(CPUARM64, 2, FileDylib));
  writeInput("plain-headers/plain.h", "int plain(void);\n");
  writeInput("fw-mac/Dyn.framework/Versions/A/Dyn",
             makeMachO(CPUARM64, 1, FileDylib));
  writeInput("fw-mac/Dyn.framework/Versions/A/Headers/Dyn.h",
             "int dyn(void);\n");
  const std::string framework = xcDir() + "/fw-mac/Dyn.framework";

  REQUIRE(ut::makeSymlink("A", framework + "/Versions/Current"));
  REQUIRE(ut::makeSymlink("Versions/Current/Dyn", framework + "/Dyn"));
  REQUIRE(ut::makeSymlink("Versions/Current/Headers", framework + "/Headers"));
  writeInput("fw-ios/Dyn.framework/Dyn", makeMachO(CPUARM64, 2, FileDylib));
  writeInput("fw-ios/Dyn.framework/Headers/Dyn.h", "int dyn(void);\n");
  writeInput("Dyn.framework.dSYM/Contents/Info.plist", "<plist/>\n");
}

// Makes the three XCFrameworks of the test project into 'libs'.
void createXCFrameworks(const std::string &libs) {
  writeLibraries();
  CHECK_EQ(
      createXCFramework({"-library", "mac/libGreet.a", "-headers", "headers",
                         "-library", "ios/libGreet.a", "-headers", "headers",
                         "-library", "sim/libGreet.a", "-headers", "headers",
                         "-output", libs + "/Greet.xcframework"})
          .exitCode,
      0);
  CHECK_EQ(createXCFramework({"-library", "dylib-mac/libPlain.dylib",
                              "-headers", "plain-headers", "-library",
                              "dylib-ios/libPlain.dylib", "-headers",
                              "plain-headers", "-output",
                              libs + "/Plain.xcframework"})
               .exitCode,
           0);
  CHECK_EQ(createXCFramework({"-framework", "fw-mac/Dyn.framework",
                              "-debug-symbols", xcDir() + "/Dyn.framework.dSYM",
                              "-framework", "fw-ios/Dyn.framework", "-output",
                              libs + "/Dyn.xcframework"})
               .exitCode,
           0);
}

} // namespace harness
