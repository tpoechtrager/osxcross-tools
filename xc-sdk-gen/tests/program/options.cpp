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
 *  exception for OpenSSL; see xc-sdk-gen/COPYING.                     *
 ***********************************************************************/

#include "common/base/platform/platform.h"
#include "program/options.h"

#include "test-framework/test.h"

namespace {

bool parse(const std::vector<std::string> &args, program::Options &options,
           std::string &error) {
  return program::parseOptions(args, options, error);
}

} // unnamed namespace

TEST("the defaults") {
  program::Options options;
  std::string error;
  REQUIRE(parse({"a.xip"}, options, error));
  CHECK_EQ(options.inputs.size(), 1u);
  CHECK_EQ(options.inputs[0], "a.xip");
  CHECK_EQ(options.run.extract.outputDir, platform::getAbsolutePath("."));
  CHECK(platform::isAbsolutePath(options.run.extract.outputDir));
  // All platforms; with -p macos it is one.
  CHECK(options.run.platforms.size() > 1);
  program::Options macos;
  REQUIRE(parse({"-p", "macos", "a.xip"}, macos, error));
  REQUIRE(macos.run.platforms.size() == 1);
  CHECK_EQ(macos.run.platforms[0], "MacOSX");
  CHECK_EQ(options.run.extract.format, extract::FORMAT_GZ);
  CHECK_EQ(options.run.extract.level, 6);
  CHECK(options.run.extract.jobs >= 1);
  // Without -j: all processors (the memory decides later).
  CHECK_EQ(options.run.extract.jobs, platform::getCpuCount());
  CHECK(options.run.jobsAuto);
  CHECK(!options.run.list);
  CHECK(!options.run.force);
  CHECK_EQ(options.run.verbosity, extract::NORMAL);
  CHECK(!options.run.extract.reproducible);
  CHECK(!options.run.extract.fullScan);
  CHECK(!options.help);
  CHECK(!options.version);
}

TEST("options in short and long form, with values in all the ways") {
  program::Options options;
  std::string error;
  REQUIRE(parse({"-o", "out", "-p", "ios,tvos", "-j", "3", "--level", "9",
                 "-l", "-f", "-v", "--reproducible", "--full-scan", "a.xip",
                 "b.xip"},
                options, error));
  CHECK_EQ(options.run.extract.outputDir, platform::getAbsolutePath("out"));
  REQUIRE(options.run.platforms.size() == 2);
  CHECK_EQ(options.run.platforms[0], "iPhoneOS");
  CHECK_EQ(options.run.platforms[1], "AppleTVOS");
  CHECK_EQ(options.run.extract.jobs, 3u);
  CHECK_EQ(options.run.extract.level, 9);
  CHECK(options.run.list);
  CHECK(options.run.force);
  CHECK_EQ(options.run.verbosity, extract::VERBOSE);
  CHECK(options.run.extract.reproducible);
  CHECK(options.run.extract.fullScan);
  CHECK_EQ(options.inputs.size(), 2u);

  REQUIRE(parse({"--output-dir=out2", "--platform=all", "--jobs=8",
                 "--level=1", "--list", "--force", "--verbose", "a.xip"},
                options, error));
  CHECK_EQ(options.run.extract.outputDir, platform::getAbsolutePath("out2"));
  CHECK_EQ(options.run.platforms.size(), 9u);
  CHECK(options.run.namedPlatforms.empty());
  CHECK_EQ(options.run.extract.jobs, 8u);
  CHECK_EQ(options.run.extract.level, 1);

  REQUIRE(parse({"-oout3", "-pmacos", "-j2", "a.xip"}, options, error));
  CHECK_EQ(options.run.extract.outputDir, platform::getAbsolutePath("out3"));
  CHECK_EQ(options.run.platforms[0], "MacOSX");
  CHECK_EQ(options.run.extract.jobs, 2u);

  // The platforms of several -p are added.
  REQUIRE(parse({"-p", "ios", "-p", "macos", "a.xip"}, options, error));
  REQUIRE(options.run.platforms.size() == 2);
  CHECK_EQ(options.run.platforms[0], "iPhoneOS");
  CHECK_EQ(options.run.platforms[1], "MacOSX");
  CHECK(options.run.namedPlatforms == options.run.platforms);

  // "all" names no platform; one that stands next to it is named.
  REQUIRE(parse({"-p", "all,ios", "a.xip"}, options, error));
  CHECK_EQ(options.run.platforms.size(), 9u);
  CHECK(options.run.namedPlatforms == std::vector<std::string>{"iPhoneOS"});
}

TEST("-- ends the options, and inputs can come between options") {
  program::Options options;
  std::string error;
  REQUIRE(parse({"a.xip", "-v", "--", "-b.xip", "--list"}, options, error));
  CHECK_EQ(options.run.verbosity, extract::VERBOSE);
  CHECK(!options.run.list);
  REQUIRE(options.inputs.size() == 3);
  CHECK_EQ(options.inputs[1], "-b.xip");
  CHECK_EQ(options.inputs[2], "--list");
}

TEST("help and version need no input") {
  program::Options options;
  std::string error;
  REQUIRE(parse({"--help"}, options, error));
  CHECK(options.help);
  REQUIRE(parse({"-h"}, options, error));
  CHECK(options.help);
  REQUIRE(parse({"--version"}, options, error));
  CHECK(options.version);
  CHECK_CONTAINS(program::usage(),
                 "usage: xc-sdk-gen [options] [<input>...]");
  CHECK_CONTAINS(program::usage(), "--reproducible");
  CHECK_CONTAINS(program::usage(), "ios-simulator");
}

TEST("usage errors") {
  struct Row {
    std::vector<std::string> args;
    const char *message;
  };
  const Row rows[] = {
      {{}, "no input"},
      {{"-v"}, "no input"},
      {{"--bogus", "a.xip"}, "unknown option --bogus"},
      {{"-x", "a.xip"}, "unknown option -x"},
      {{"-o"}, "needs a value"},
      {{"a.xip", "--level"}, "needs a value"},
      {{"-o", "", "a.xip"}, "output directory"},
      {{"-p", "linux", "a.xip"}, "unknown platform 'linux'"},
      {{"-p", "macOS", "a.xip"}, "unknown platform"},
      {{"-p", ",", "a.xip"}, "no platform"},
      {{"-j", "0", "a.xip"}, "jobs"},
      {{"-j", "1025", "a.xip"}, "jobs"},
      {{"-j", "x", "a.xip"}, "jobs"},
      {{"-j", "-1", "a.xip"}, "jobs"},
      {{"--level", "13", "a.xip"}, "level"},
      {{"--level=", "a.xip"}, "level"},
      {{"--reproducible=1", "a.xip"}, "takes no value"},
      {{"-v=1", "a.xip"}, "unknown"},
  };

  for (const Row &row : rows) {
    ut::Context context(row.message);
    program::Options options;
    std::string error;
    CHECK(!parse(row.args, options, error));
    CHECK_CONTAINS(error, row.message);
  }
}

TEST("-q, -v and -vv choose how much is said") {
  program::Options options;
  std::string error;
  REQUIRE(parse({"a.xip"}, options, error));
  CHECK_EQ(options.run.verbosity, extract::NORMAL);
  REQUIRE(parse({"-q", "a.xip"}, options, error));
  CHECK_EQ(options.run.verbosity, extract::QUIET);
  REQUIRE(parse({"--quiet", "a.xip"}, options, error));
  CHECK_EQ(options.run.verbosity, extract::QUIET);
  REQUIRE(parse({"-v", "a.xip"}, options, error));
  CHECK_EQ(options.run.verbosity, extract::VERBOSE);
  REQUIRE(parse({"-vv", "a.xip"}, options, error));
  CHECK_EQ(options.run.verbosity, extract::DEBUG);
  REQUIRE(parse({"-v", "--verbose", "a.xip"}, options, error));
  CHECK_EQ(options.run.verbosity, extract::DEBUG);
  CHECK(!parse({"-q", "-v", "a.xip"}, options, error));
  CHECK_CONTAINS(error, "-q and -v");
  CHECK(!parse({"-vq", "a.xip"}, options, error));
  CHECK(program::usage().find("--quiet") != std::string::npos);
}

TEST("the help text has lines of at most 80 columns, also the platform list") {
  const std::string text = program::usage();
  size_t start = 0;

  while (start < text.size()) {
    const size_t end = text.find('\n', start);
    CHECK(end - start <= 80);
    start = end + 1;
  }

  CHECK_CONTAINS(text, "or all (default: all)");
  CHECK_CONTAINS(text, "xros-simulator,");
}

TEST("-j is taken as given, and --no-verify turns the checksum off") {
  program::Options options;
  std::string error;
  REQUIRE(parse({"-j", "5", "a.xip"}, options, error));
  CHECK_EQ(options.run.extract.jobs, 5u);
  CHECK(!options.run.jobsAuto);
  // More threads than processors are taken, too.
  REQUIRE(parse({"-j", "1024", "a.xip"}, options, error));
  CHECK_EQ(options.run.extract.jobs, 1024u);
  CHECK(!options.run.jobsAuto);

  REQUIRE(parse({"a.xip"}, options, error));
  CHECK(options.run.verify);
  REQUIRE(parse({"--no-verify", "a.xip"}, options, error));
  CHECK(!options.run.verify);
  CHECK_CONTAINS(program::usage(), "--no-verify");
  CHECK_CONTAINS(program::usage(), "a damaged download is not");
}

TEST("no input is allowed where the program searches for an installation") {
  program::Options options;
  std::string error;
  CHECK(!program::parseOptions({"-l"}, options, error));
  CHECK_CONTAINS(error, "no input file");
  REQUIRE(program::parseOptions({"-l"}, options, error, true));
  CHECK(options.inputs.empty());
  CHECK(options.run.list);
  // The other mistakes are still found.
  CHECK(!program::parseOptions({"-p", "linux"}, options, error, true));
  CHECK_CONTAINS(error, "unknown platform 'linux'");
}

TEST("--verify-signature cannot be used with --no-verify") {
  program::Options options;
  std::string error;
  REQUIRE(parse({"--verify-signature", "a.xip"}, options, error));
  CHECK(options.run.verifySignature);
  REQUIRE(parse({"a.xip"}, options, error));
  CHECK(!options.run.verifySignature);
  CHECK(!parse({"--verify-signature", "--no-verify", "a.xip"}, options,
               error));
  CHECK_CONTAINS(error, "--verify-signature and --no-verify cannot be used "
                        "together");
}
