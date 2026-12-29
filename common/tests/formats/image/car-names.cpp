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

#include "common/formats/image/car-names.h"

#include <algorithm>
#include <cstdlib>
#include <map>
#include <sstream>
#include <string>
#include <vector>

#include "common/base/util/text.h"
#include "common/tests/harness/python.h"
#include "test-framework/test.h"

using image::assignCarIdentifiers;
using image::composeCarName;
using image::decomposeCarName;
using image::hashCarLocale;
using image::hashCarName;

namespace {

std::map<std::string, uint16_t> assign(const std::vector<std::string> &names) {
  std::map<std::string, uint16_t> identifiers;
  std::string error;
  if (!assignCarIdentifiers(names, identifiers, error))
    FAIL("no identifiers: " + error);
  return identifiers;
}

} // unnamed namespace

// The first five are identifiers that actool of Xcode 27.3 gave.
TEST("the hash of an asset name") {
  CHECK_EQ(hashCarName("Big"), 576);
  CHECK_EQ(hashCarName("Flat"), 20465);
  CHECK_EQ(hashCarName("Logo"), 7295);
  CHECK_EQ(hashCarName("Mono"), 1223);
  CHECK_EQ(hashCarName("Tint"), 35121);
  // Equal in NFC.
  CHECK_EQ(hashCarName("Gr\u00fcn"), 4238);
  CHECK_EQ(hashCarName("Gru\u0308n"), 4238);
  // Two UTF-16 units.
  CHECK_EQ(hashCarName("\U0001f600"), 26012);
  CHECK_EQ(hashCarLocale("\u00e9"), 13906);
  CHECK_EQ(hashCarLocale("e\u0301"), 30664);
  CHECK_EQ(hashCarLocale("\u212b"), 34644);
  // The sum is 0.
  CHECK_EQ(hashCarName("n21297"), 1);
  CHECK_EQ(hashCarName("n143235"), 1);
}

TEST("asset names are composed and decomposed") {
  CHECK_EQ(composeCarName("u\u0308"), "\u00fc");
  CHECK_EQ(decomposeCarName("\u00fc"), "u\u0308");
  // The marks are ordered, and one of the same class is blocked.
  CHECK_EQ(composeCarName("a\u0301\u0323"), "\u1ea1\u0301");
  CHECK_EQ(composeCarName("a\u0301\u0301"), "\u00e1\u0301");
  // U+212B and U+0958 are never the result.
  CHECK_EQ(composeCarName("\u212b"), "\u00c5");
  CHECK_EQ(composeCarName("\u0958"), "\u0915\u093c");
  CHECK_EQ(composeCarName("\u1112\u1161\u11ab"), "\ud55c");
  CHECK_EQ(composeCarName("\u0301"), "\u0301");
}

// Compares every code point that Python knows, alone and in sequences of
// letters and marks.
TEST("NFC and NFD are those of Python") {
  const std::string script = R"(
import random
import sys
import unicodedata
random.seed(1)
known = [c for c in range(1, 0x110000) if not 0xd800 <= c < 0xe000 and
         unicodedata.category(chr(c)) not in ("Cn", "Co")]
parts = {ord(c) for code in known
         for c in unicodedata.normalize("NFD", chr(code))
         if unicodedata.decomposition(chr(code))}
parts |= {c for c in known if unicodedata.combining(chr(c))}
parts |= set(range(0x1100, 0x1200)) & set(known)
parts |= set(range(0xac00, 0xac00 + 60))
parts = sorted(parts)
texts = [chr(c) for c in known if not 0x4e00 <= c < 0xa000 and
         not 0x17000 <= c < 0x18d00 and not 0x20000 <= c < 0x2f800]
marks = [c for c in parts if unicodedata.combining(chr(c))]
for c in known:
    d = unicodedata.normalize("NFD", chr(c))
    if len(d) > 1 and not 0xac00 <= c < 0xd7a4:
        texts += [d, d + chr(random.choice(marks)),
                  d[0] + chr(random.choice(marks)) + d[1:]]
for _ in range(20000):
    texts.append("".join(chr(random.choice(random.choice((parts, marks))))
                         for _ in range(random.randint(2, 6))))
for text in texts:
    for form in (text, unicodedata.normalize("NFC", text),
                 unicodedata.normalize("NFD", text)):
        sys.stdout.write(form.encode("utf-8").hex() + " ")
    sys.stdout.write("\n")
)";
  const auto decode = [](const std::string &hex) {
    std::string text;
    for (size_t i = 0; i + 1 < hex.size(); i += 2)
      text += static_cast<char>(
          std::strtoul(hex.substr(i, 2).c_str(), nullptr, 16));
    return text;
  };
  std::istringstream lines(harness::runPython(script).out);
  std::string text, nfc, nfd;
  size_t count = 0, wrong = 0;
  for (; lines >> text >> nfc >> nfd; ++count) {
    const bool right = composeCarName(decode(text)) == decode(nfc) &&
                       decomposeCarName(decode(text)) == decode(nfd);
    if (!right && ++wrong <= 5)
      CHECK_EQ(text, "NFC " + nfc + " NFD " + nfd);
  }
  CHECK_EQ(wrong, 0u);
  CHECK(count > 60000);
}

TEST("asset names with the same hash get different identifiers") {
  // The first three have the hash 1000, the next one 1001.
  std::vector<std::string> names = {"n162390", "n30207", "n95176", "n111356",
                                    "Big"};
  const std::map<std::string, uint16_t> expected = {{"n111356", 1001},
                                                    {"n162390", 1000},
                                                    {"n30207", 1002},
                                                    {"n95176", 1003},
                                                    {"Big", 576}};
  CHECK(assign(names) == expected);
  std::reverse(names.begin(), names.end());
  CHECK(assign(names) == expected);

  // After the last number comes 1.
  CHECK((assign({"n57096", "n71675", "n107617"}) ==
         std::map<std::string, uint16_t>{
             {"n107617", 65535}, {"n57096", 1}, {"n71675", 2}}));

  // One name in two forms.
  CHECK((assign({"Gru\u0308n", "Gr\u00fcn"}) ==
         std::map<std::string, uint16_t>{{"Gr\u00fcn", 4238}}));
}

TEST("asset names can use every identifier") {
  std::vector<std::string> names;
  for (int i = 0; i < 65535; ++i)
    names.push_back("n" + std::to_string(i));
  std::vector<bool> seen(65536);
  for (const auto &entry : assign(names)) {
    CHECK(entry.second != 0 && !seen[entry.second]);
    seen[entry.second] = true;
  }

  names.push_back("another");
  std::map<std::string, uint16_t> identifiers;
  std::string error;
  CHECK(!assignCarIdentifiers(names, identifiers, error));
  CHECK_EQ(error, "the catalog has more than 65535 names");
}

TEST("asset names that are not text are refused") {
  std::string error;
  CHECK(!image::checkCarName("", error));
  CHECK_EQ(error, "the name of an asset is empty");
  CHECK(!image::checkCarName("a\xff", error));
  CHECK_EQ(error, "the name of an asset is not valid UTF-8");
  CHECK(!image::checkCarName(std::string("a\0b", 3), error));
  CHECK_EQ(error, "the name of an asset contains a NUL");
  std::map<std::string, uint16_t> identifiers;
  CHECK(!assignCarIdentifiers({"a", ""}, identifiers, error));
}
