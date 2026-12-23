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

// Verifying what CodeResources does not seal: the root directory of an app
// or a framework, the other versions of a framework and _CodeSignature/. The
// messages are those of Apple's codesign on macOS 26.

#include <cstdio>
#include <functional>

#include <sys/stat.h>
#include <unistd.h>

#include "bundle/structure.h"
#include "common/base/util/file.h"
#include "harness/bundles.h"
#include "harness/program.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

const char *const UnsealedRoot = "unsealed contents present in the bundle root";
const char *const UnsealedFramework =
    "unsealed contents present in the root directory of an embedded framework";
const char *const Ambiguous =
    "bundle format is ambiguous (could be app or framework)";
const char *const BadVersion =
    "embedded framework contains modified or invalid version";
const char *const NotRegular =
    "the main executable or Info.plist must be a regular file (no symlinks, "
    "etc.)";
const char *const LibPath = "/Contents/Frameworks/Lib.framework";

struct Case {
  const char *name;
  std::function<void(const std::string &)> change; // of the directory
  const char *message;                             // nullptr: valid
};

std::function<void(const std::string &)> file(const std::string &name,
                                              unsigned mode = 0644) {
  return [=](const std::string &dir) {
    REQUIRE(ut::writeFile(dir + "/" + name, "text\n", mode));
  };
}

std::function<void(const std::string &)> directory(const std::string &name) {
  return [=](const std::string &dir) {
    REQUIRE(ut::makeDirs(dir + "/" + name));
  };
}

std::function<void(const std::string &)> linkTo(const std::string &name,
                                              const std::string &target) {
  return [=](const std::string &dir) {
    unlink((dir + "/" + name).c_str());
    REQUIRE(ut::makeSymlink(target, dir + "/" + name));
  };
}

// App.app of makeMacApp(), signed with --deep.
std::string makeSignedApp() {
  const std::string app = harness::makeMacApp();
  // The links that Xcode makes in the root directory of a framework.
  const std::string lib = app + LibPath;

  for (const char *name : {"Lib", "Resources"}) {
    unlink((lib + "/" + name).c_str());
    REQUIRE(ut::makeSymlink(std::string("Versions/Current/") + name,
                            lib + "/" + name));
  }

  REQUIRE(harness::runCodesign({"-s", "-", "--deep", app}).exitCode == 0);
  return app;
}

std::string check(const std::string &path,
                   const std::vector<std::string> &options) {
  std::vector<std::string> args = {"-v"};
  args.insert(args.end(), options.begin(), options.end());
  args.push_back(path);
  const ut::RunResult result = harness::runCodesign(args);
  CHECK_EQ(result.exitCode, result.err.empty() ? 0 : 1);
  return result.err;
}

} // unnamed namespace

TEST("unsealed contents in the root directory of an app") {
  const Case cases[] = {
      {"file", file("evil"), UnsealedRoot},
      {"directory", directory("evil"), UnsealedRoot},
      {"link", linkTo("evil", "/tmp"), UnsealedRoot},
      {"executable .DS_Store", file(".DS_Store", 0755), UnsealedRoot},
      {"Icon", file("Icon"), UnsealedRoot},
      {".DS_Store", file(".DS_Store"), nullptr},
      {"Icon\\r", file("Icon\r"), nullptr},
      {".LSOverride", file(".LSOverride"), nullptr},
      {".SoftwareDepot.tracking", file(".SoftwareDepot.tracking"), nullptr},
  };

  for (const Case &item : cases) {
    ut::Context context(item.name);
    ut::removeAll(ut::tmpDir() + "/App.app");
    const std::string app = makeSignedApp();
    item.change(app);
    CHECK_EQ(check(app, {}),
             item.message ? app + ": " + item.message + "\n" : std::string());
    CHECK_EQ(check(app, {"--no-strict"}), "");
  }
}

TEST("unsealed contents in the root directory of a framework") {
  const Case cases[] = {
      {"unchanged", [](const std::string &) {}, nullptr},
      {"file", file("evil"), UnsealedFramework},
      {"directory", directory("evil"), UnsealedFramework},
      {"foreign link", linkTo("evil", "/tmp"), UnsealedFramework},
      {"link to another name", linkTo("Headers", "Versions/Current/Resources"),
       UnsealedFramework},
      {"link out of the framework", linkTo("Lib", "/nonexistent"),
       UnsealedFramework},
      {"library link to another file",
       linkTo("Lib", "Versions/Current/Resources/Info.plist"), Ambiguous},
      {"library", [](const std::string &dir) {
         REQUIRE(!unlink((dir + "/Lib").c_str()));
         REQUIRE(ut::writeFile(dir + "/Lib", "text\n", 0755));
       }, Ambiguous},
      {"file in Versions", file("Versions/evil"), UnsealedFramework},
      {"link in Versions", linkTo("Versions/evil", "A"), UnsealedFramework},
      {"Current with a path", linkTo("Versions/Current", "../Versions/A"),
       UnsealedFramework},
      {"Current with ./", linkTo("Versions/Current", "./A"), nullptr},
      {"link to the version", linkTo("Lib", "Versions/A/Lib"), nullptr},
      {"link with ./", linkTo("Lib", "./Versions/Current/Lib"), nullptr},
      {".DS_Store", file(".DS_Store"), nullptr},
      {".DS_Store in Versions", file("Versions/.DS_Store"), nullptr},
      {"module.map", file("module.map"), nullptr},
      {"executable module.map", file("module.map", 0755), UnsealedFramework},
  };

  for (const Case &item : cases) {
    ut::Context context(item.name);
    ut::removeAll(ut::tmpDir() + "/App.app");
    const std::string app = makeSignedApp();
    const std::string lib = app + LibPath;
    item.change(lib);
    CHECK_EQ(check(lib, {}),
             item.message ? lib + ": " + item.message + "\n" : std::string());
    CHECK_EQ(check(lib, {"--no-strict"}), "");

    // The app does not seal these files, either.
    for (const std::vector<std::string> &options :
         {std::vector<std::string>(), std::vector<std::string>{"--deep"}})
      CHECK_EQ(check(app, options),
               item.message ? app + ": " + item.message +
                                  "\nIn subcomponent: " +
                                  util::getRealPath(lib) + "\n"
                            : std::string());

    CHECK_EQ(check(app, {"--no-strict"}), "");
  }
}

TEST("the other versions of a nested framework") {
  const auto copy = [](const std::string &dir) {
    std::string error;
    REQUIRE(util::copyTree(dir + "/Versions/A", dir + "/Versions/B", {}));
  };
  const auto changed = [&](const std::string &name) {
    return [=](const std::string &dir) {
      copy(dir);
      std::string data;
      REQUIRE(ut::readFile(dir + "/Versions/B/" + name, data));
      data[data.size() / 2] ^= 1;
      REQUIRE(ut::writeFile(dir + "/Versions/B/" + name, data, 0755));
    };
  };
  const auto resigned = [&](const std::string &dir) {
    copy(dir);
    REQUIRE(harness::runCodesign({"-s", "-", "-f", "-i", "other",
                                  "--bundle-version=B", dir})
                .exitCode == 0);
  };
  const Case cases[] = {
      {"copy", copy, nullptr},
      {"empty", directory("Versions/B"), BadVersion},
      {"changed Info.plist", changed("Resources/Info.plist"), BadVersion},
      {"signed by somebody else", resigned, BadVersion},
  };

  for (const Case &item : cases) {
    ut::Context context(item.name);
    ut::removeAll(ut::tmpDir() + "/App.app");
    const std::string app = makeSignedApp();
    const std::string lib = app + LibPath;
    item.change(lib);
    // The framework itself only stands for its current version.
    CHECK_EQ(check(lib, {}), "");

    for (const std::vector<std::string> &options :
         {std::vector<std::string>(), std::vector<std::string>{"--deep"}})
      CHECK_EQ(check(app, options),
               item.message ? app + ": " + item.message +
                                  "\nIn subcomponent: " +
                                  util::getRealPath(lib) + "\n"
                            : std::string());

    CHECK_EQ(check(app, {"--no-strict"}), "");
  }

  // From -vvv on, they are listed like other nested code.
  ut::removeAll(ut::tmpDir() + "/App.app");
  const std::string valid = makeSignedApp();
  copy(valid + LibPath);
  const std::string shown =
      util::getRealPath(valid + LibPath) + "/Versions/B\n";
  CHECK_CONTAINS(harness::runCodesign({"-vvv", valid}).err,
                 "/Versions/Current/.\n--prepared:" + shown + "--validated:" +
                     shown);

  // The code and the resources only with --deep.
  for (const char *name : {"Lib", "Resources/en.lproj/x"}) {
    ut::Context context(name);
    ut::removeAll(ut::tmpDir() + "/App.app");
    const std::string app = makeSignedApp();
    const std::string lib = app + LibPath;

    if (std::string(name) == "Lib") {
      copy(lib);
      std::string data;
      REQUIRE(ut::readFile(lib + "/Versions/B/Lib", data));
      data[0x1000] ^= 1;
      REQUIRE(ut::writeFile(lib + "/Versions/B/Lib", data, 0755));
    } else {
      copy(lib);
      REQUIRE(ut::writeFile(lib + "/Versions/B/" + name, "text\n"));
    }

    CHECK_EQ(check(app, {}), "");
    CHECK_EQ(check(app, {"--deep"}),
             app + ": " + BadVersion + "\nIn subcomponent: " +
                 util::getRealPath(lib) + "\n");
  }
}

TEST("unsealed contents in _CodeSignature") {
  const Case cases[] = {
      {"file", file("evil"), UnsealedRoot},
      {"directory", directory("evil"), UnsealedRoot},
      {"link", linkTo("evil", "CodeResources"), UnsealedRoot},
      {".DS_Store", file(".DS_Store"), UnsealedRoot},
      {"CodeSignature", file("CodeSignature"), UnsealedRoot},
      {"CodeDirectory", file("CodeDirectory"), UnsealedRoot},
      {"empty CodeSignature", [](const std::string &dir) {
         REQUIRE(ut::writeFile(dir + "/CodeSignature", ""));
       }, nullptr},
  };

  for (const Case &item : cases) {
    ut::Context context(item.name);
    ut::removeAll(ut::tmpDir() + "/App.app");
    const std::string app = makeSignedApp();
    item.change(app + "/Contents/_CodeSignature");
    CHECK_EQ(check(app, {}),
             item.message ? app + ": " + item.message + "\n" : std::string());
    CHECK_EQ(check(app, {"--no-strict"}), "");
  }

  // In nested code only with --deep.
  ut::removeAll(ut::tmpDir() + "/App.app");
  const std::string app = makeSignedApp();
  REQUIRE(ut::writeFile(app + LibPath + "/Versions/A/_CodeSignature/evil",
                        "text\n"));
  CHECK_EQ(check(app, {}), "");
  CHECK_CONTAINS(check(app, {"--deep"}), UnsealedRoot);

  // The signature of a bundle without an executable is in this directory.
  const std::string bundle = ut::tmpDir() + "/Data.bundle";
  harness::writeInfoPlist(bundle + "/Contents/Info.plist", "com.example.data",
                          "");
  REQUIRE(harness::runCodesign({"-s", "-", bundle}).exitCode == 0);
  CHECK_EQ(check(bundle, {}), "");
}

TEST("the main executable and Info.plist are regular files") {
  for (const char *name : {"MacOS/App", "Info.plist"}) {
    ut::Context context(name);
    ut::removeAll(ut::tmpDir() + "/App.app");
    const std::string app = makeSignedApp();
    const std::string path = app + "/Contents/" + name;
    const std::string moved = ut::tmpDir() + "/moved";
    REQUIRE(!rename(path.c_str(), moved.c_str()));
    REQUIRE(ut::makeSymlink(moved, path));
    CHECK_EQ(check(app, {}), app + ": " + NotRegular + "\n");
    CHECK_EQ(check(app, {"--no-strict"}), "");
  }
}

TEST("checkRoot without a signature") {
  // As signing can use it.
  const std::string app = harness::makeMacApp();
  bundle::Bundle bundle;
  std::string error;
  verify::Status status = verify::INVALID;
  REQUIRE(bundle::openBundle(app, "", bundle, error));
  CHECK(bundle::checkRoot(bundle, status, error));
  CHECK_EQ(status, verify::VALID);
  REQUIRE(ut::writeFile(app + "/evil", "text\n"));
  CHECK(bundle::checkRoot(bundle, status, error));
  CHECK_EQ(status, verify::UNSEALED_ROOT);
  ut::removeAll(app);
  CHECK(!bundle::checkRoot(bundle, status, error));
}

TEST("a FIFO in a bundle or instead of a file") {
  const std::string app = makeSignedApp();
  const std::string contents = app + "/Contents/";
  const std::string unsupported =
      app + ": unsupported resource found (something not a directory, file or "
            "symlink)\n";
  const std::string pipe = contents + "Resources/pipe";
  REQUIRE(!mkfifo(pipe.c_str(), 0600));
  CHECK_EQ(check(app, {}), unsupported);
  CHECK_EQ(check(app, {"--no-strict"}), "");
  REQUIRE(!unlink(pipe.c_str()));
  CHECK_EQ(check(app, {}), "");

  const auto replace = [&](const std::string &path,
                           const std::string &message) {
    ut::Context context(path);
    const std::string saved = ut::tmpDir() + "/saved";
    REQUIRE(!rename(path.c_str(), saved.c_str()));
    REQUIRE(!mkfifo(path.c_str(), 0600));
    CHECK_EQ(check(app, {}), app + ": " + message + "\n");
    REQUIRE(!rename(saved.c_str(), path.c_str()));
  };
  replace(contents + "Resources/a.txt",
          "unsupported resource found (something not a directory, file or "
          "symlink)");
  replace(contents + "Info.plist",
          "bundle format unrecognized, invalid, or unsuitable");
  replace(contents + "_CodeSignature/CodeResources",
          "invalid resource directory (directory or signature have been "
          "modified)");
  replace(contents + "MacOS/App", "code object is not signed at all");

  // Apple's codesign on macOS 26 waits for a writer.
  const std::string fifo = ut::tmpDir() + "/fifo";
  REQUIRE(!mkfifo(fifo.c_str(), 0600));
  CHECK_EQ(check(fifo, {}),
           fifo + ": object file format unrecognized, invalid, or "
                  "unsuitable\n");
}

TEST("a symbolic link .DS_Store") {
  const std::string app = makeSignedApp();
  const std::string message = app + ": .DS_Store files cannot be a symlink\n";

  for (const char *name : {".DS_Store", ".ds_store"}) {
    const std::string link = app + "/Contents/Resources/en.lproj/" + name;
    REQUIRE(ut::makeSymlink("Localizable.strings", link));
    CHECK_EQ(check(app, {}), message);
    CHECK_EQ(check(app, {"--no-strict"}), message);
    REQUIRE(!unlink(link.c_str()));
  }

  CHECK_EQ(check(app, {}), "");
}
