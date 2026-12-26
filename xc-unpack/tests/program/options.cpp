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

TEST("-j takes a number of threads for x, ls and cat") {
  program::Options o;
  std::string error;
  CHECK_EQ(o.request.jobs, 0u);
  REQUIRE(parse({"x", "a", "-C", "out", "-j", "3"}, o, error));
  CHECK_EQ(o.request.jobs, 3u);
  REQUIRE(parse({"-j12", "ls", "a"}, o, error));
  CHECK_EQ(o.request.jobs, 12u);
  REQUIRE(parse({"cat", "a", "--jobs", "1024"}, o, error));
  CHECK_EQ(o.request.jobs, 1024u);
  CHECK(!parse({"ls", "a", "-j", "0"}, o, error));
  CHECK(!parse({"ls", "a", "-j", "1025"}, o, error));
  CHECK(!parse({"ls", "a", "-jx"}, o, error));
  CHECK(!parse({"ls", "a", "-j"}, o, error));
  CHECK(!parse({"info", "a", "-j", "2"}, o, error));
  CHECK(error.find("only for x, ls and cat") != std::string::npos);
}

TEST("--volume takes a name or number for ls, cat, x and rsrc") {
  program::Options o;
  std::string error;

  for (const char *command : {"ls", "x"}) {
    REQUIRE(parse({command, "a", "--volume", "Data"}, o, error));
    CHECK(o.request.hasVolume);
    CHECK_EQ(o.request.volume, "Data");
  }

  REQUIRE(parse({"cat", "--volume=1", "a", "path"}, o, error));
  CHECK_EQ(o.request.volume, "1");
  CHECK(!parse({"info", "a", "--volume", "1"}, o, error));
  CHECK_CONTAINS(error, "--volume is only for");
  CHECK(!parse({"ls", "a", "--volume"}, o, error));
  CHECK_CONTAINS(error, "needs a name or number");
}

TEST("x takes the target, the limit and the paths") {
  program::Options o;
  std::string error;
  REQUIRE(parse({"x", "a", "-C", "out"}, o, error));
  CHECK_EQ(o.command, std::string("x"));
  CHECK_EQ(o.request.directory, std::string("out"));
  CHECK(o.request.selection.empty());
  CHECK_EQ(o.request.maxSize, handler::DefaultMaxSize);
  REQUIRE(parse({"x", "a", "-C", "out", "./p/q/", "r", "--max-size", "12"}, o,
                error));
  REQUIRE(o.request.selection.size() == 2u);
  CHECK_EQ(o.request.selection[0], std::string("p/q"));
  CHECK_EQ(o.request.selection[1], std::string("r"));
  CHECK_EQ(o.request.maxSize, 12u);
  REQUIRE(parse({"-C", "out", "x", "a", "--", "-s"}, o, error));
  CHECK_EQ(o.request.selection[0], std::string("-s"));
  REQUIRE(parse({"x", "a", "-C", "out", "--max-size",
                 "9223372036854775807"}, o, error));
  CHECK(!parse({"x", "a", "-C", "out", "--max-size",
                "9223372036854775808"}, o, error));
  CHECK(!parse({"x", "a", "-C", "out", "../p"}, o, error));
  CHECK_CONTAINS(error, "'..'");
  CHECK(!parse({"x", "a", "-C", "out", "a//b"}, o, error));
  CHECK(!parse({"x", "a", "-C", "out", "/p"}, o, error));
  // Without -C the target is the current directory.
  REQUIRE(parse({"x", "a"}, o, error));
  CHECK_EQ(o.request.directory, std::string("."));
  CHECK(!o.request.replace);
  REQUIRE(parse({"x", "a", "-f"}, o, error));
  CHECK(o.request.replace);
  REQUIRE(parse({"-f", "x", "a", "-C", "out", "-f", "p"}, o, error));
  CHECK(o.request.replace);
  CHECK_EQ(o.request.directory, std::string("out"));
  CHECK(!parse({"x", "a", "-C", ""}, o, error));
  CHECK_CONTAINS(error, "-C needs a directory");
  CHECK(!parse({"x", "a", "-C"}, o, error));
  CHECK(!parse({"cat", "a", "-f"}, o, error));
  CHECK_CONTAINS(error, "-f is only for x");
  CHECK(!parse({"x", "-C", "out"}, o, error));
  CHECK(!parse({"ls", "a", "-C", "out"}, o, error));
  CHECK_CONTAINS(error, "only for x");
  CHECK(!parse({"cat", "a", "--max-size", "1"}, o, error));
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
  REQUIRE(parse({"--version", "--bogus"}, o, error));
  CHECK(o.version);
  REQUIRE(parse({"cat", "a", "--", "--version"}, o, error));
  CHECK(!o.version);
  CHECK(!parse({"--vers"}, o, error));
  CHECK_CONTAINS(program::usage(), "--version");
}

TEST("wrong command lines are refused with a reason") {
  program::Options o;
  std::string error;
  CHECK(!parse({}, o, error));
  CHECK_CONTAINS(error, "no command");
  CHECK(!parse({"y", "a"}, o, error));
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

TEST("--verify-signature excludes --no-verify and some commands") {
  program::Options o;
  std::string error;
  REQUIRE(parse({"--verify-signature", "x", "a"}, o, error));
  CHECK(o.request.verifySignature);
  CHECK(o.request.verify);
  REQUIRE(parse({"cat", "a", "--verify-signature"}, o, error));
  CHECK(!parse({"--verify-signature", "--no-verify", "ls", "a"}, o, error));
  CHECK_CONTAINS(error, "--verify-signature and --no-verify exclude each "
                        "other");
  CHECK(!parse({"--verify-signature", "bench", "a", "2"}, o, error));
  CHECK_CONTAINS(error, "--verify-signature is only for info, ls, cat and x");
  REQUIRE(parse({"ls", "a"}, o, error));
  CHECK(!o.request.verifySignature);
}
