/***********************************************************************
 *  OSXCross xcodebuild                                                *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see xcodebuild/COPYING.                     *
 ***********************************************************************/


// JSON output (src/json/json.h). The expected layout and key order are
// those of Apple's xcodebuild 26.6 (-list -json, -showBuildSettings -json).

#include <algorithm>
#include <string>
#include <vector>

#include "framework/test.h"
#include "json/json.h"

namespace {

plist::Value strings(const std::vector<std::string> &items) {
  plist::Value array = plist::makeArray();

  for (const std::string &item : items)
    array.append(plist::makeString(item));

  return array;
}

} // unnamed namespace

TEST("the layout of -list -json") {
  plist::Value project = plist::makeDict();
  project.set("name", plist::makeString("tool"));
  project.set("targets", strings({"tool"}));
  project.set("schemes", strings({"tool"}));
  project.set("configurations", strings({"Debug", "Release"}));
  plist::Value root = plist::makeDict();
  root.set("project", project);

  CHECK_EQ(json::write(root),
           "{\n"
           "  \"project\" : {\n"
           "    \"configurations\" : [\n"
           "      \"Debug\",\n"
           "      \"Release\"\n"
           "    ],\n"
           "    \"name\" : \"tool\",\n"
           "    \"schemes\" : [\n"
           "      \"tool\"\n"
           "    ],\n"
           "    \"targets\" : [\n"
           "      \"tool\"\n"
           "    ]\n"
           "  }\n"
           "}\n");
}

// The keys of -showBuildSettings -json come in this order.
TEST("the order of keys") {
  const std::vector<std::string> measured = {
      "__DIAGNOSE_DEPRECATED_ARCHS",
      "__ORIGINAL_SDK_DEFINED_LLVM_TARGET_TRIPLE_SYS",
      "_BOOL_",
      "_BOOL_NO",
      "_IS_EMPTY_",
      "ACTION",
      "APPLY_RULES_IN_COPY_HEADERS",
      "arch",
      "ARCHS",
      "ARCHS_BASE",
      "GCC_WARN_64_TO_32_BIT_CONVERSION",
      "GCC3_VERSION",
      "GENERATE_INFOPLIST_FILE",
      "USER_LIBRARY_DIR",
      "VALID_ARCHS",
      "VALIDATE_DEVELOPMENT_ASSET_PATHS",
      "VALIDATE_PRODUCT",
      "variant",
      "VERBOSE_PBXCP",
  };
  std::vector<std::string> keys = measured;
  std::reverse(keys.begin(), keys.end());
  std::sort(keys.begin(), keys.end(), json::compareKeys);
  CHECK_EQ(keys.size(), measured.size());

  for (size_t i = 0; i < keys.size(); ++i)
    CHECK_EQ(keys[i], measured[i]);
}

TEST("strings, numbers, booleans and empty containers") {
  plist::Value root = plist::makeArray();
  root.append(plist::makeString("/a/b \"q\" \\ \n\t\x01 \xc3\xa4"));
  root.append(plist::makeInteger(-3));
  root.append(plist::makeBoolean(true));
  root.append(plist::makeArray());
  root.append(plist::makeDict());
  root.append(plist::Value());

  CHECK_EQ(json::write(root),
           "[\n"
           "  \"/a/b \\\"q\\\" \\\\ \\n\\t\\u0001 \xc3\xa4\",\n"
           "  -3,\n"
           "  true,\n"
           "  [\n\n  ],\n"
           "  {\n\n  },\n"
           "  null\n"
           "]\n");
}
