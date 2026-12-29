/***********************************************************************
 *  OSXCross xc-project-build                                          *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see xc-project-build/COPYING.               *
 ***********************************************************************/

#include <string>

#include "package/manifest.h"
#include "test-framework/test.h"

namespace {

// A manifest with one target; name and path as they are in the JSON.
std::string manifest(const std::string &name, const std::string &path) {
  return "warning: a line of the host\n{\"name\":\"Pkg\",\"targets\":[{"
         "\"name\":\"" +
         name + "\",\"type\":\"regular\",\"path\":\"" + path +
         "\"}],\"products\":[]}";
}

bool parses(const std::string &name, const std::string &path) {
  package::Manifest parsed;
  std::string error;
  return package::parseManifest(manifest(name, path), parsed, error);
}

} // unnamed namespace

TEST("a manifest after lines of the host is read") {
  CHECK(parses("Lib", "Sources/Lib"));
}

TEST("names of a manifest that are no file names are rejected") {
  for (const char *name :
       {"", ".", "..", "-o", "a/b", "a\\\\b", "$(HOME)", "a`b", "a\\nb",
        "a'b"})
    CHECK(!parses(name, "Sources"));
}

TEST("paths of a manifest that leave the package are rejected") {
  CHECK(!parses("Lib", "/etc"));
  CHECK(!parses("Lib", "../Lib"));
  CHECK(!parses("Lib", "Sources/../../Lib"));
  CHECK(parses("Lib", "Sources/../Lib"));
}

TEST("an array where a manifest names a kind by a key is skipped") {
  package::Manifest parsed;
  std::string error;
  CHECK(package::parseManifest(
      "{\"name\":\"Pkg\",\"products\":[{\"name\":\"Lib\",\"type\":[1]}],"
      "\"targets\":[{\"name\":\"Lib\",\"type\":\"regular\","
      "\"dependencies\":[[1]],\"settings\":[{\"kind\":[1]}]}]}",
      parsed, error));
}
