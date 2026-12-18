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
#include "program/options.h"

#include "test-framework/test.h"

namespace {

bool parse(const std::vector<std::string> &args, program::Options &options,
           std::string &error) {
  return program::parseOptions(args, options, error);
}

} // unnamed namespace

TEST("--format and --level: the defaults and the range of each format") {
  program::Options options;
  std::string error;
  REQUIRE(parse({"a.aea"}, options, error));
  CHECK_EQ(options.run.extract.format, extract::FORMAT_GZ);
  CHECK_EQ(options.run.extract.level, 6);

  REQUIRE(parse({"--format", "gz", "a.aea"}, options, error));
  CHECK_EQ(options.run.extract.format, extract::FORMAT_GZ);
  CHECK_EQ(options.run.extract.level, 6);

  REQUIRE(parse({"--format=xz", "a.aea"}, options, error));
  CHECK_EQ(options.run.extract.format, extract::FORMAT_XZ);
  CHECK_EQ(options.run.extract.level, 5);

  // The level may come before the format.
  REQUIRE(parse({"--level", "12", "--format", "gz", "a.aea"}, options, error));
  CHECK_EQ(options.run.extract.level, 12);
  REQUIRE(parse({"--format", "gz", "--level", "1", "a.aea"}, options, error));
  CHECK_EQ(options.run.extract.level, 1);
  REQUIRE(parse({"--level", "0", "--format", "xz", "a.aea"}, options, error));
  CHECK_EQ(options.run.extract.level, 0);
  REQUIRE(parse({"--level", "12", "a.aea"}, options, error));
  CHECK_EQ(options.run.extract.format, extract::FORMAT_GZ);
  CHECK_EQ(options.run.extract.level, 12);
}

TEST("--format and --level: what is refused") {
  struct Row {
    std::vector<std::string> args;
    const char *message;
  };
  const Row rows[] = {
      {{"--format", "bz2", "a.aea"}, "must be gz or xz"},
      {{"--format", "", "a.aea"}, "must be gz or xz"},
      {{"--format"}, "needs a value"},
      {{"--level", "0", "a.aea"}, "gz must be from 1 to 12"},
      {{"--level", "12", "--format", "xz", "a.aea"}, "xz must be from 0 to 9"},
      {{"--format", "gz", "--level", "0", "a.aea"}, "gz must be from 1 to 12"},
      {{"--format", "gz", "--level", "13", "a.aea"}, "level"},
      {{"--level", "x", "a.aea"}, "level"},
      {{"--level", "-1", "a.aea"}, "level"}};

  for (const Row &row : rows) {
    ut::Context context(row.args.empty() ? "" : row.args[0] + " ...");
    program::Options options;
    std::string error;
    CHECK(!parse(row.args, options, error));
    CHECK_CONTAINS(error, row.message);
  }
}
