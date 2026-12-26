/***********************************************************************
 *  OSXCross codesign                                                  *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see codesign/COPYING.                       *
 ***********************************************************************/

// Checks bundles whose CodeResources was not written by codesign.

#include <cstdio>

#include <unistd.h>

#include "common/base/plist/plist.h"
#include "common/base/util/bytes.h"
#include "common/crypto/crypto.h"
#include "harness/bundles.h"
#include "harness/signatures.h"
#include "test-framework/files.h"
#include "harness/program.h"
#include "test-framework/test.h"

namespace {

plist::Value hash(crypto::HashAlgorithm algorithm, const std::string &data) {
  return plist::makeData(
      util::toString(crypto::hash(algorithm, util::toBytes(data))));
}

// An app that is signed with CodeDirectories of 'types'.
struct App {
  explicit App(const std::string &types)
      : root(harness::makeMacApp()), contents(root + "/Contents/") {
    // codesign refuses "sha1" alone, as Apple's tool does.
    const std::string list = types == "sha1" ? "sha1,sha1" : types;
    REQUIRE(harness::runCodesign({"-s", "-", "--deep",
                                  "--digest-algorithm=" + list, root})
                .exitCode == 0);
    std::string data;
    REQUIRE(ut::readFile(contents + "_CodeSignature/CodeResources", data));
    REQUIRE(plist::parse(data, sealed));
  }

  // Seals 'value' as CodeResources and checks the app.
  std::string check(const plist::Value &value,
                    const std::string &option = "--strict") const {
    harness::sealResources(contents + "MacOS/App",
                           contents + "_CodeSignature/CodeResources",
                           plist::writeXML(value));
    const ut::RunResult result =
        harness::runCodesign({"-vv", option, root});
    return result.exitCode ? result.err + result.out : "";
  }

  std::string root;
  std::string contents;
  plist::Value sealed;
};

} // unnamed namespace

TEST("CodeResources has a hash for each CodeDirectory") {
  const std::string content = "resource a\n";
  const plist::Value sha1 = hash(crypto::SHA1, content);

  struct {
    const char *types;
    std::vector<std::string> keys;
  } const cases[] = {
      // Measured with Apple's codesign on macOS 26, except for
      // sha256_truncated, which it does not know.
      {"sha1", {}},
      {"sha256", {"hash2"}},
      {"sha384", {"hash4"}},
      {"sha256_truncated", {"hash3"}},
      {"sha1,sha256", {"hash", "hash2"}},
      {"sha384,sha256", {"hash2", "hash4"}},
      {"sha1,sha384", {"hash", "hash4"}},
  };

  for (const auto &item : cases) {
    ut::Context context(item.types);
    const App app(item.types);
    const plist::Value &seal = app.sealed["files2"]["Resources/a.txt"];
    CHECK(app.sealed["files"]["Resources/a.txt"].string == sha1.string);

    if (item.keys.empty()) {
      CHECK(seal.type == plist::Value::DATA);
      CHECK(seal.string == sha1.string);
    } else {
      CHECK(seal.keys == item.keys);
    }

    CHECK_EQ(harness::runCodesign({"-v", "--deep", app.root}).err, "");
    ut::removeAll(app.root);
  }
}

TEST("a file needs its hash for each CodeDirectory") {
  const std::string content = "resource a\n";
  const plist::Value sha1 = hash(crypto::SHA1, content);
  const plist::Value sha256 = hash(crypto::SHA256, content);

  struct {
    const char *types;
    bool hash;  // SHA-1
    bool hash2; // SHA-256
    const char *expected;
  } const cases[] = {
      // Measured with Apple's codesign on macOS 26.
      {"sha1", true, false, ""},
      {"sha1", true, true, ""},
      {"sha1", false, true, "invalid"},
      {"sha256", true, false, "modified"},
      {"sha256", true, true, ""},
      {"sha256", false, true, ""},
      {"sha1,sha256", true, false, "modified"},
      {"sha1,sha256", true, true, ""},
      {"sha1,sha256", false, true, "invalid"},
  };

  for (const auto &item : cases) {
    ut::Context context(std::string(item.types) + (item.hash ? " hash" : "") +
                        (item.hash2 ? " hash2" : ""));
    const App app(item.types);
    plist::Value seal = plist::makeDict();

    if (item.hash)
      seal.set("hash", sha1);

    if (item.hash2)
      seal.set("hash2", sha256);

    plist::Value value = app.sealed;
    plist::Value files = value["files2"];
    files.set("Resources/a.txt", seal);
    value.set("files2", files);
    const std::string expected = item.expected;
    const std::string message = app.check(value);

    if (expected.empty())
      CHECK_EQ(message, "");
    else if (expected == "invalid")
      CHECK_EQ(message,
               app.root + ": the sealed resource directory is invalid\n");
    else
      CHECK_CONTAINS(message, "file modified: ");

    // The bytes of a file are compared in every case.
    REQUIRE(ut::writeFile(app.contents + "Resources/a.txt", "changed\n"));
    CHECK(!app.check(value).empty());
    ut::removeAll(app.root);
  }
}

TEST("an entry of CodeResources that is only a hash") {
  const App app("sha1");
  plist::Value value = app.sealed;
  plist::Value files = value["files2"];
  files.set("Resources/a.txt", hash(crypto::SHA1, "resource a\n"));
  value.set("files2", files);
  CHECK_EQ(app.check(value), "");
  REQUIRE(ut::writeFile(app.contents + "Resources/a.txt", "changed\n"));
  CHECK_CONTAINS(app.check(value), "file modified: ");
}

TEST("CodeResources of version 1") {
  const App app("sha1");
  plist::Value value = app.sealed;
  value.remove("rules2");
  value.remove("files2");
  const std::string text = app.contents + "Resources/a.txt";
  CHECK_EQ(app.check(value),
           app.root + ": resource envelope is obsolete (version 1 "
                      "signature)\n");
  CHECK_EQ(app.check(value, "--no-strict"), "");

  // It seals Resources/ without its links.
  REQUIRE(ut::makeSymlink("a.txt", app.contents + "Resources/new-link"));
  REQUIRE(ut::writeFile(app.contents + "MacOS/new", "new"));
  CHECK_EQ(app.check(value, "--no-strict"), "");

  REQUIRE(ut::writeFile(text, "changed\n"));
  CHECK_CONTAINS(app.check(value, "--no-strict"),
                 "file modified: " + text + "\n");
  REQUIRE(!unlink(text.c_str()));
  CHECK_CONTAINS(app.check(value, "--no-strict"),
                 "file missing: " + text + "\n");
  REQUIRE(ut::makeSymlink("en.lproj", text));
  CHECK_CONTAINS(app.check(value, "--no-strict"),
                 "file modified: " + text + "\n");
  REQUIRE(ut::writeFile(app.contents + "Resources/new.txt", "new"));
  CHECK_CONTAINS(app.check(value, "--no-strict"), "file added: ");
}

TEST("CodeResources without one of its parts") {
  const App app("sha1,sha256");
  const std::string missing = app.root + ": code has no resources but "
                                         "signature indicates they must be "
                                         "present\n";
  const std::string invalid =
      app.root + ": the sealed resource directory is invalid\n";

  for (const char *option : {"--strict", "--no-strict"}) {
    ut::Context context(option);

    for (const char *key : {"rules", "files"}) {
      plist::Value value = app.sealed;
      value.remove(key);
      CHECK_EQ(app.check(value, option), missing);
      value.set(key, plist::makeString("x"));
      CHECK_EQ(app.check(value, option), missing);
    }

    plist::Value value = app.sealed;
    value.remove("rules2");
    CHECK_EQ(app.check(value, option), invalid);
    value.set("rules2", plist::makeString("x"));
    CHECK_EQ(app.check(value, option), invalid);
    value = app.sealed;
    value.set("files2", plist::makeString("x"));
    CHECK_EQ(app.check(value, option), invalid);
  }
}

TEST("every architecture seals CodeResources") {
  const App app("sha256");
  const std::string executable = app.contents + "MacOS/App";
  const std::string arm = ut::tmpDir() + "/arm";
  const std::string x86 = harness::copyMachO("x86_64-exe", "x86");
  REQUIRE(harness::runCodesign({"-s", "-", x86}).exitCode == 0);
  REQUIRE(!rename(executable.c_str(), arm.c_str()));

  for (const std::vector<std::string> &slices :
       {std::vector<std::string>({arm, x86}),
        std::vector<std::string>({x86, arm})}) {
    ut::Context context(slices.front());
    harness::writeUniversal(executable, slices);
    CHECK_EQ(harness::runCodesign({"-v", app.root}).err,
             app.root + ": code has no resources but signature indicates they "
                        "must be present\n");
    CHECK_EQ(harness::runCodesign({"-v", "-a", "arm64", app.root}).err, "");
  }
}
