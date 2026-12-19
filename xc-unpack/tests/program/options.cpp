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
 *  exception for OpenSSL; see xc-unpack/COPYING.                      *
 ***********************************************************************/

#include "program/options.h"

#include "test-framework/test.h"

namespace {

bool parse(const std::vector<std::string> &args, program::Options &options,
           std::string &error) {
  options = program::Options();
  return program::parseOptions(args, options, error);
}

} // unnamed namespace

TEST("the commands take their arguments") {
  program::Options o;
  std::string error;
  REQUIRE(parse({"info", "a"}, o, error));
  CHECK_EQ(o.command, std::string("info"));
  CHECK_EQ(o.file, std::string("a"));
  REQUIRE(parse({"ls", "a", "-s"}, o, error));
  CHECK(o.request.hash);
  REQUIRE(parse({"ls", "-s", "a"}, o, error));
  CHECK(o.request.hash);
  REQUIRE(parse({"cat", "a"}, o, error));
  CHECK(!o.request.hasPath);
  REQUIRE(parse({"cat", "a", "p/q"}, o, error));
  CHECK(o.request.hasPath);
  CHECK_EQ(o.request.path, std::string("p/q"));
  REQUIRE(parse({"dump", "a", "3"}, o, error));
  CHECK_EQ(o.request.partition, 3u);
  REQUIRE(parse({"bench", "a", "8"}, o, error));
  CHECK_EQ(o.request.threads, 8u);
  REQUIRE(parse({"rsrc", "a", "p"}, o, error));
  CHECK_EQ(o.request.path, std::string("p"));
}

TEST("the options can stand anywhere and -- ends them") {
  program::Options o;
  std::string error;
  REQUIRE(parse({"--no-verify", "-v", "cat", "a", "--format", "gzip"}, o,
                error));
  CHECK(!o.request.verify);
  CHECK(o.verbose);
  CHECK(o.forced);
  CHECK_EQ(o.format, detect::GZIP);
  REQUIRE(parse({"--format=xar", "ls", "a"}, o, error));
  CHECK_EQ(o.format, detect::XAR);
  REQUIRE(parse({"cat", "a", "--", "-s"}, o, error));
  CHECK_EQ(o.request.path, std::string("-s"));
  REQUIRE(parse({"ls", "--raw", "a"}, o, error));
  CHECK(o.request.raw);
  REQUIRE(parse({"--help"}, o, error));
  CHECK(o.help);
}

TEST("wrong command lines are refused with a reason") {
  program::Options o;
  std::string error;
  CHECK(!parse({}, o, error));
  CHECK_CONTAINS(error, "no command");
  CHECK(!parse({"x", "a"}, o, error));
  CHECK_CONTAINS(error, "unknown command");
  CHECK(!parse({"info"}, o, error));
  CHECK(!parse({"info", "a", "b"}, o, error));
  CHECK(!parse({"dump", "a"}, o, error));
  CHECK(!parse({"dump", "a", "x"}, o, error));
  CHECK(!parse({"bench", "a", "0"}, o, error));
  CHECK(!parse({"bench", "a", "5000"}, o, error));
  CHECK(!parse({"cat", "a", "-s"}, o, error));
  CHECK_CONTAINS(error, "-s is only for ls");
  CHECK(!parse({"info", "a", "--raw"}, o, error));
  CHECK(!parse({"ls", "--bogus", "a"}, o, error));
  CHECK_CONTAINS(error, "unknown option");
  CHECK(!parse({"ls", "--format", "nope", "a"}, o, error));
  CHECK_CONTAINS(error, "unknown format name");
  CHECK(!parse({"ls", "a", "--format"}, o, error));
}
