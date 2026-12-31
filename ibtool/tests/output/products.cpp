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
 *  exception for OpenSSL; see ibtool/COPYING.                         *
 ***********************************************************************/

#include "common/base/plist/plist.h"
#include "output/folder-check.h"
#include "output/link.h"
#include "output/names.h"
#include "output/products.h"
#include "output/strings.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

output::Compiled makeCompiled(int major, int minor, const char *data) {
  output::Compiled compiled;
  compiled.runtime = target::Version(major, minor);
  compiled.result.nibs.push_back(nib::Nib{"", util::toBytes(data)});
  return compiled;
}

} // unnamed namespace

TEST("equal results give one file, different ones a folder") {
  std::vector<output::Compiled> results = {makeCompiled(10, 13, "a"),
                                           makeCompiled(10, 14, "a")};
  output::removeRepeated(results);
  std::vector<util::Publisher::File> files;
  std::vector<util::Publisher::Folder> folders;
  output::addXib("/o/x.nib", results, files, folders);
  REQUIRE(files.size() == 1);
  CHECK(folders.empty());

  results = {makeCompiled(10, 13, "a"), makeCompiled(10, 14, "b"),
             makeCompiled(11, 0, "b")};
  output::removeRepeated(results);
  files.clear();
  output::addXib("/o/x.nib", results, files, folders);
  REQUIRE(folders.size() == 1);
  REQUIRE(folders[0].files.size() == 2);
  CHECK_EQ(folders[0].files[0].path, "keyedobjects-101300.nib");
  CHECK_EQ(folders[0].files[1].path, "keyedobjects-101400.nib");
}

TEST("the files of an iOS NIB are named after the systems") {
  std::vector<output::Compiled> results = {makeCompiled(12, 0, "a"),
                                           makeCompiled(12, 3, "a"),
                                           makeCompiled(13, 0, "b"),
                                           makeCompiled(14, 0, "c")};
  for (output::Compiled &compiled : results)
    compiled.platform = target::IOS;
  output::removeRepeated(results);
  std::vector<util::Publisher::File> files;
  std::vector<util::Publisher::Folder> folders;
  output::addXib("/o/x.nib", results, files, folders);
  REQUIRE(folders.size() == 1);
  REQUIRE(folders[0].files.size() == 3);
  CHECK_EQ(folders[0].files[0].path, "runtime.nib");
  CHECK_EQ(folders[0].files[1].path, "objects-13.0+.nib");
  CHECK_EQ(folders[0].files[2].path, "objects-14.0+.nib");
}

TEST("NIBs of two systems are compared by name") {
  std::vector<output::Compiled> results(2);
  results[0].result.nibs = {nib::Nib{"a", util::toBytes("1")},
                            nib::Nib{"b", util::toBytes("2")}};
  results[1].result.nibs = {results[0].result.nibs[1],
                            results[0].result.nibs[0]};
  output::removeRepeated(results);
  CHECK_EQ(results.size(), size_t(1));
}

TEST("the systems of a storyboard have the same Info.plist") {
  std::vector<output::Compiled> results(2);
  results[0].result.info = plist::makeDict();
  results[1].result.info = plist::makeDict();
  std::string error;
  CHECK(output::checkStoryboard(results, error));
  results[1].result.info.set("key", plist::makeString("value"));
  CHECK(!output::checkStoryboard(results, error));
  CHECK_CONTAINS(error, "internal error");
}

TEST("property lists count for the size of the output") {
  std::vector<output::Compiled> results(1);
  results[0].result.nibs = {nib::Nib{"a", util::toBytes("1234")}};
  results[0].result.info = plist::makeDict();
  results[0].result.info.set("key", plist::makeString("value"));
  const util::Publisher::Folder folder =
      output::makeStoryboard("/o/s.storyboardc", results);
  CHECK_EQ(output::getSize({}, {folder}),
           4 + plist::writeBinary(results[0].result.info).size());
}

TEST("a XIB has one NIB") {
  std::vector<output::Compiled> results = {makeCompiled(10, 13, "a")};
  std::string error;
  CHECK(output::checkXib(results, error));
  results.push_back(output::Compiled());
  CHECK(!output::checkXib(results, error));
  CHECK_CONTAINS(error, "internal error");
  results.back() = results.front();
  results.back().result.nibs.push_back(results.front().result.nibs[0]);
  CHECK(!output::checkXib(results, error));
}

TEST("names of NIBs are checked as a set") {
  const auto check = [](const std::vector<std::string> &names,
                        const std::vector<std::string> &later) {
    std::vector<output::Compiled> results(2);
    for (const std::string &name : names)
      results[0].result.nibs.push_back(nib::Nib{name, util::Bytes()});
    for (const std::string &name : later)
      results[1].result.nibs.push_back(nib::Nib{name, util::Bytes()});
    std::string error;
    return output::checkStoryboard(results, error);
  };
  CHECK(check({"a", "b"}, {"b", "a"}));
  CHECK(!check({"a", "A"}, {"a", "A"}));
  CHECK(!check({"a", "a"}, {"a", "a"}));
  CHECK(!check({"a/b"}, {"a/b"}));
  CHECK(!check({"a\\b"}, {"a\\b"}));
  CHECK(!check({std::string("a\0b", 3)}, {std::string("a\0b", 3)}));
  CHECK(!check({".a"}, {".a"}));
  CHECK(!check({""}, {""}));
  CHECK(!check({"\xc3\xa9"}, {"\xc3\xa9"}));
  CHECK(!check({"a"}, {"b"}));
  CHECK(!check({"a"}, {"a", "b"}));
}

TEST("names of files from outside") {
  CHECK(output::isFileName("de"));
  CHECK(!output::isFileName(""));
  CHECK(!output::isFileName(".."));
  CHECK(!output::isFileName("a/b"));
  CHECK(!output::isFileName(std::string("a\0b", 3)));
  CHECK_EQ(output::getStem("/a.b/Main.storyboard"), "Main");

  output::StringsFile file;
  CHECK(output::parseStringsArgument("de:a:b", file));
  CHECK_EQ(file.path, "a:b");
  CHECK(!output::parseStringsArgument("../x:a", file));
  CHECK(!output::parseStringsArgument("de:", file));
}

TEST("folders that may be replaced") {
  const std::string dir = ut::tmpDir();
  std::string error;
  REQUIRE(ut::makeDirs(dir + "/empty.storyboardc"));
  CHECK(output::isCompiledFolder(dir + "/empty.storyboardc", error));

  REQUIRE(ut::writeFile(dir + "/x.nib/keyedobjects-101300.nib", "a"));
  CHECK(output::isCompiledFolder(dir + "/x.nib", error));
  REQUIRE(ut::writeFile(dir + "/x.nib/other", "a"));
  CHECK(!output::isCompiledFolder(dir + "/x.nib", error));

  // Without the Info.plist of a storyboard.
  REQUIRE(ut::writeFile(dir + "/s.storyboardc/MainMenu.nib", "a"));
  CHECK(!output::isCompiledFolder(dir + "/s.storyboardc", error));
  CHECK_CONTAINS(error, "not a compiled storyboard");

  REQUIRE(ut::makeSymlink(dir + "/empty.storyboardc",
                          dir + "/link.storyboardc"));
  CHECK(!output::isCompiledFolder(dir + "/link.storyboardc", error));
}

TEST("linking counts all inputs against one limit") {
  const std::string dir = ut::tmpDir();
  const std::string info(100, 'x');
  output::Linked linked;
  linked.budget = output::Budget(info.size());
  CHECK(linked.budget.take(info.size()));
  CHECK(!linked.budget.take(1));

  for (const char *name : {"/a.storyboardc", "/b.storyboardc"}) {
    REQUIRE(ut::writeFile(dir + name + "/Info.plist",
                          "<plist><dict><key>NSStoryboardMainMenu</key>"
                          "<string>MainMenu</string>"
                          "<key>NSStoryboardVersion</key><integer>1</integer>"
                          "</dict></plist>"));
    REQUIRE(ut::writeFile(dir + name + "/MainMenu.nib", std::string(300, 'n')));
  }
  linked.budget = output::Budget(700);
  std::string error;
  CHECK(output::addLinked(dir + "/a.storyboardc", dir + "/app", linked, error));
  const std::string second = dir + "/b.storyboardc";
  CHECK(!output::addLinked(second, dir + "/app", linked, error));
  CHECK_EQ(error, "the output is too large");
}

TEST("StringsFiles.plist names only absolute paths") {
  std::vector<output::StringsFile> files;
  const auto read = [&](const std::string &path) {
    files.clear();
    return output::readStringsList("<plist><dict><key>de</key><string>" + path +
                                       "</string></dict></plist>",
                                   files);
  };
  CHECK(read("/a/de.strings"));
  CHECK(!read("a/de.strings"));
  CHECK(!read(""));
  CHECK(!read(std::string("/a\0b.strings", 12)));
}
