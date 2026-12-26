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

#include "common/base/macho/archive.h"

#include <string>
#include <vector>

#include "test-framework/test.h"

namespace {

// A member header: the name field, then the size of the content.
std::string header(const std::string &name, size_t size) {
  std::string out = name + std::string(16 - name.size(), ' ');
  out += "0           0     0     100644  ";
  const std::string number = std::to_string(size);
  return out + number + std::string(10 - number.size(), ' ') + "`\n";
}

std::string member(const std::string &name, const std::string &content) {
  return header(name, content.size()) + content +
         (content.size() & 1 ? "\n" : "");
}

bool parse(const std::string &data,
           std::vector<macho::ArchiveMember> &members) {
  std::string error;
  return macho::parseArchive(reinterpret_cast<const uint8_t *>(data.data()),
                             data.size(), members, error);
}

std::string content(const std::string &data, const macho::ArchiveMember &m) {
  return data.substr(m.offset, m.size);
}

} // unnamed namespace

TEST("the members of a BSD archive") {
  // #1/<n>: the name is in front of the content.
  const std::string data =
      "!<arch>\n" + member("__.SYMDEF", "table") + member("a.o", "odd") +
      member("#1/8", std::string("long.o\0\0", 8) + "code");
  std::vector<macho::ArchiveMember> members;
  REQUIRE(parse(data, members));
  REQUIRE(members.size() == 2);
  CHECK_EQ(members[0].name, "a.o");
  CHECK_EQ(content(data, members[0]), "odd");
  CHECK_EQ(members[1].name, "long.o");
  CHECK_EQ(content(data, members[1]), "code");
}

TEST("the members of a GNU archive") {
  const std::string data = "!<arch>\n" + member("/", "table") +
                           member("//", "a_very_long_name_of_it.o/\n") +
                           member("a.o/", "x") + member("/0", "yz");
  std::vector<macho::ArchiveMember> members;
  REQUIRE(parse(data, members));
  REQUIRE(members.size() == 2);
  CHECK_EQ(members[0].name, "a.o");
  CHECK_EQ(members[1].name, "a_very_long_name_of_it.o");
}

TEST("GNU members that share a long name are refused") {
  const std::string names = member("//", std::string(1000, 'n') + "/\n");
  std::vector<macho::ArchiveMember> members;
  const std::string one = "!<arch>\n" + names + member("/0", "");
  REQUIRE(parse(one, members));
  REQUIRE(members.size() == 1);
  CHECK_EQ(members[0].name, std::string(1000, 'n'));
  CHECK(!parse(one + member("/0", "") + member("/0", ""), members));
}

TEST("damaged archives") {
  std::vector<macho::ArchiveMember> members;
  const std::string good = "!<arch>\n" + member("a.o", "code");
  CHECK(!parse("!<arch>X" + member("a.o", "code"), members));
  CHECK(!parse(good.substr(0, good.size() - 1), members));
  CHECK(!parse(good.substr(0, 30), members));
  CHECK(!parse("!<arch>\n" + member("/99", "x"), members));
  CHECK(!parse("!<arch>\n" + member("#1/99", "x"), members));
  CHECK(parse("!<arch>\n", members));
  CHECK(members.empty());
}
