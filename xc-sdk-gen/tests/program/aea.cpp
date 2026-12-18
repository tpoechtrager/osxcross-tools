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

TEST("--full-index is an option") {
  program::Options options;
  std::string error;
  REQUIRE(program::parseOptions({"--full-index", "a.aea"}, options, error));
  CHECK(options.run.extract.fullIndex);
  CHECK(options.run.extract.verifySegments);
  REQUIRE(program::parseOptions({"a.aea"}, options, error));
  CHECK(!options.run.extract.fullIndex);
}

TEST("--no-verify switches off the SHA-256 of the segments") {
  program::Options options;
  std::string error;
  REQUIRE(program::parseOptions({"--no-verify", "a.aea"}, options, error));
  CHECK(!options.run.verify);
  CHECK(!options.run.extract.verifySegments);
  REQUIRE(program::parseOptions({"a.aea"}, options, error));
  CHECK(options.run.verify);
  CHECK(options.run.extract.verifySegments);
}
