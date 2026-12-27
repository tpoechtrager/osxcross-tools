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
 *  exception for OpenSSL; see actool/COPYING.                         *
 ***********************************************************************/

#ifndef ACTOOL_TESTS_HARNESS_CATALOG_H
#define ACTOOL_TESTS_HARNESS_CATALOG_H

// Catalogs made by the tests, and what actool writes for them.

#include <string>
#include <vector>

#include "common/formats/image/car-reader.h"
#include "harness/run.h"

namespace harness {

extern const std::string Info; // the "info" of a Contents.json

std::string path(const std::string &name); // in the directory of the test
std::string write(const std::string &name, const std::string &content);
std::string read(const std::string &name);

// A catalog or group with its Contents.json.
void makeGroup(const std::string &folder);

// An entry for all idioms with 'values', such as "\"scale\":\"2x\"".
std::string entry(const std::string &values);

void makeSet(const std::string &folder, const std::string &list,
             const std::vector<std::string> &entries);

// A "color" with the given components, as texts, in 'space'.
std::string color(const std::string &red, const std::string &space = "srgb");

std::vector<std::string> arguments(const std::string &catalog,
                                   const std::string &out);

// Compiles 'catalog' for macOS 11.0 with the messages as text.
Result compile(const std::vector<std::string> &extra = {},
               const std::string &catalog = "A.xcassets",
               const std::string &out = "out");

// Compiles 'catalog' into "out" for 'platform' and 'target'.
Result compileFor(const std::string &platform, const std::string &target,
                  const std::vector<std::string> &extra = {},
                  const std::string &catalog = "A.xcassets");

// All of out/Assets.car as text.
std::string dump(const std::string &name);

size_t count(const std::string &text, const std::string &part);

// The renditions of the asset 'name' in out/Assets.car, one line each with
// their attributes, without the identifier: "scale=1 idiom=2 : 1 0.5 0 1" for
// a color, or the name of the file.
std::string describe(const std::string &name);

} // namespace harness

#endif // ACTOOL_TESTS_HARNESS_CATALOG_H
