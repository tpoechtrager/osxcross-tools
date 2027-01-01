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

#include "harness/nib-query.h"

#include <cstdio>

#include "common/base/util/file.h"
#include "harness/compare.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace harness {

using resources::NibArchive;

std::string readData(const std::string &name) {
  std::string text;
  REQUIRE(ut::readFile(ut::sourceDir() + "/tests/data/" + name, text));
  return text;
}

void checkSameOutput(const std::string &first, const std::string &second) {
  std::string kept[2];
  for (size_t i = 0; i < 2; ++i) {
    const Result result = compile(
        "x.storyboard", i ? second : first,
        {"--target-device", "iphone", "--minimum-deployment-target", "17.0"});
    ut::Context context(result.out);
    REQUIRE(result.status == 0);
    kept[i] = ut::tmpDir() + "/" + std::to_string(i) + ".storyboardc";
    REQUIRE(std::rename((ut::tmpDir() + "/out/x.storyboardc").c_str(),
                        kept[i].c_str()) == 0);
  }
  Comparison comparison;
  compareProducts(kept[0], kept[1], comparison);
  CHECK(comparison.same());
  CHECK(comparison.tolerated.empty());
}

Result compile(const std::string &name, const std::string &document,
               const std::vector<std::string> &options) {
  const std::string input = ut::tmpDir() + "/Base.lproj/" + name;
  const std::string out = ut::tmpDir() + "/out";
  REQUIRE(ut::writeFile(input, document));
  ut::makeDirs(out);
  std::vector<std::string> args = options;
  args.push_back("--output-format");
  args.push_back("human-readable-text");
  if (name.find(".storyboard") != std::string::npos) {
    args.push_back("--compilation-directory");
    args.push_back(out);
  } else {
    args.push_back("--compile");
    args.push_back(out + "/menu.nib");
  }
  args.push_back(input);
  return runTool(args);
}

NibArchive readNib(const std::string &name) {
  util::Bytes data;
  NibArchive archive;
  std::string error;
  REQUIRE(util::readFile(ut::tmpDir() + "/out/" + name, data));
  REQUIRE(resources::parseNibArchive(data, archive, error));
  return archive;
}

namespace {

const NibArchive::Value *find(const NibArchive &archive, size_t object,
                              const std::string &key) {
  for (const NibArchive::Value &value : archive.objects[object].values)
    if (archive.keys[value.key] == key)
      return &value;
  return nullptr;
}

const std::string &getClass(const NibArchive &archive, size_t object) {
  return archive.classes[archive.objects[object].classIndex].name;
}

std::vector<size_t> getList(const NibArchive &archive, size_t object,
                            const std::string &key) {
  const NibArchive::Value *list = find(archive, object, key);
  REQUIRE(list && list->type == NibArchive::OBJECT);
  std::vector<size_t> items;
  for (const NibArchive::Value &value : archive.objects[list->integer].values)
    if (value.type == NibArchive::OBJECT)
      items.push_back(value.integer);
  return items;
}

} // unnamed namespace

std::string get(const NibArchive &archive, size_t object,
                const std::string &key) {
  const NibArchive::Value *value = find(archive, object, key);
  if (!value)
    return "-";
  if (value->type == NibArchive::NIL)
    return "nil";
  if (value->type == NibArchive::BOOL_TRUE)
    return "true";
  if (value->type == NibArchive::BOOL_FALSE)
    return "false";
  if (value->type == NibArchive::DATA)
    return util::toString(value->data);
  if (value->type != NibArchive::OBJECT)
    return std::to_string(value->integer);
  if (find(archive, value->integer, "NS.bytes"))
    return get(archive, value->integer, "NS.bytes");
  return getClass(archive, value->integer);
}

std::vector<std::string> getObjects(const NibArchive &archive) {
  const NibArchive::Value *data = find(archive, 0, "IB.objectdata");
  REQUIRE(data);
  std::vector<std::string> objects;
  for (const size_t object : getList(archive, data->integer, "NSObjectsKeys")) {
    std::string name = get(archive, object, "NSTitle");
    if (name == "-")
      name = get(archive, object, "NSClassName");
    if (name == "-")
      name = "";
    objects.push_back(getClass(archive, object) + " " + name);
  }
  return objects;
}

size_t findTitled(const NibArchive &archive, const std::string &className,
                  const std::string &title) {
  for (size_t i = 0; i < archive.objects.size(); ++i)
    if (getClass(archive, i) == className &&
        get(archive, i, "NSTitle") == title)
      return i;
  FAIL("no " + className + " with the title " + title);
}

std::string change(std::string text, const std::string &from,
                   const std::string &to) {
  const size_t at = text.find(from);
  if (at == std::string::npos)
    FAIL("not in the document: " + from);
  return text.replace(at, from.size(), to);
}

} // namespace harness
