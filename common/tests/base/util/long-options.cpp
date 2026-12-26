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
 *  exception for OpenSSL; see common/COPYING.                         *
 ***********************************************************************/

#include "common/base/util/long-options.h"

#include "test-framework/test.h"

namespace {

const util::LongOption Options[] = {{"root", util::NEEDS_VALUE},
                                    {"quiet", util::NO_VALUE},
                                    {"version", util::NEEDS_VALUE},
                                    {"verbose", util::NO_VALUE},
                                    {"stamp", util::OPTIONAL_VALUE}};

std::string readAll(const std::vector<std::string> &args) {
  util::LongOptionReader reader(args, Options);
  std::string name, value, out;

  while (true) {
    switch (reader.read(name, value)) {
    case util::LongOptionReader::OPTION:
      out += "[" + name + "=" + value + "]";
      break;
    case util::LongOptionReader::OPERAND:
      out += "(" + value + ")";
      break;
    case util::LongOptionReader::ERROR:
      return out + "error: " + value;
    case util::LongOptionReader::END:
      return out;
    }
  }
}

} // unnamed namespace

TEST("long options are read as getopt_long() reads them") {
  CHECK_EQ(readAll({"a", "--root", "--b", "--qu", "--root=", "--", "--quiet"}),
           "(a)[root=--b][quiet=][root=](--quiet)");
  CHECK_EQ(readAll({"--ver"}), "error: option `--ver' is ambiguous");
  CHECK_EQ(readAll({"--x=1"}), "error: unrecognized option `--x'");
  CHECK_EQ(readAll({"--"}), "");
  CHECK_EQ(readAll({"--root"}), "error: option `--root' requires an argument");
  CHECK_EQ(readAll({"--quiet=1"}),
           "error: option `--quiet' doesn't allow an argument");
  CHECK_EQ(readAll({"-q"}), "error: invalid option -- q");
  CHECK_EQ(readAll({"-", ""}), "(-)()");
  CHECK_EQ(readAll({"--stamp", "a", "--stamp=b"}),
           "[stamp=](a)[stamp=b]");
}

TEST("a further value of an option is taken if it is no option") {
  const std::vector<std::string> args = {"--root", "a", "b", "--quiet"};
  util::LongOptionReader reader(args, Options);
  std::string name, value;
  REQUIRE(reader.read(name, value) == util::LongOptionReader::OPTION);
  CHECK(reader.takeOperand(value));
  CHECK_EQ(value, "b");
  CHECK(!reader.takeOperand(value));
}
