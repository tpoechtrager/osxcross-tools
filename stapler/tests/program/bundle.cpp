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
 *  exception for OpenSSL; see stapler/COPYING.                        *
 ***********************************************************************/

#include <csignal>

#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include "common/base/platform/platform.h"
#include "common/base/util/file.h"
#include "harness/fixtures.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

std::string ticketPath(const std::string &app) {
  return app + "/Contents/CodeResources";
}

bool exists(const std::string &path) { return util::pathExists(path); }

// The names in Contents, so that a temporary file that was left is seen.
std::vector<std::string> contentsOf(const std::string &app) {
  std::vector<std::string> names;
  REQUIRE(util::listDirectory(app + "/Contents", names));
  return names;
}

unsigned modeOf(const std::string &path) {
  platform::FileInfo info;
  REQUIRE(platform::getFileInfo(path, false, info));
  return info.mode;
}

} // unnamed namespace

TEST("staple and validate an app with two architectures and two digests") {
  const harness::Setup setup;
  const std::string app = harness::makeApp("App", "universal");
  const std::string seal =
      harness::readText(app + "/Contents/_CodeSignature/CodeResources");
  harness::Result result = setup.run({"validate", app});
  CHECK_EQ(result.status, 66);
  CHECK_CONTAINS(result.err, "has no ticket");

  const std::vector<harness::TicketEntry> entries = harness::entriesOfApp(app);
  REQUIRE(entries.size() == 4u);
  const util::Bytes ticket = setup.makeTicket(entries);
  result = setup.staple(app, ticket);
  CHECK_EQ(result.status, 0);
  CHECK_EQ(result.out + result.err, "");
  CHECK(harness::readBytes(ticketPath(app)) == ticket);
  CHECK_EQ(modeOf(ticketPath(app)), 0644u);
  CHECK_EQ(harness::readText(app + "/Contents/_CodeSignature/CodeResources"),
           seal);
  harness::runCodesign({"--verify", app});

  result = setup.run({"validate", app});
  CHECK_EQ(result.status, 0);
  CHECK_EQ(result.out + result.err, "");
  result = setup.run({"validate", "-v", app + "/"});
  CHECK_EQ(result.status, 0);
  CHECK_CONTAINS(result.out, "Revocation cannot be seen");

  // The same ticket again writes nothing: the file stays the same one.
  platform::FileInfo first, second;
  REQUIRE(platform::getFileInfo(ticketPath(app), false, first));
  CHECK_EQ(setup.staple(app, ticket).status, 0);
  REQUIRE(platform::getFileInfo(ticketPath(app), false, second));
  CHECK_EQ(first.file, second.file);

  // Another ticket replaces the old one and keeps the mode.
  REQUIRE(platform::setMode(ticketPath(app), 0640));
  std::vector<harness::TicketEntry> more = entries;
  more.emplace_back(2, util::Bytes(20, 7));
  const util::Bytes newer = setup.makeTicket(more);
  CHECK_EQ(setup.staple(app, newer).status, 0);
  CHECK(harness::readBytes(ticketPath(app)) == newer);
  CHECK_EQ(modeOf(ticketPath(app)), 0640u);
}

TEST("the ticket has to name the best CodeDirectory of each architecture") {
  const harness::Setup setup;
  const std::string app = harness::makeApp("App", "universal");
  const std::vector<harness::TicketEntry> entries = harness::entriesOfApp(app);
  std::vector<harness::TicketEntry> strong, weak, oneArch;

  for (const harness::TicketEntry &entry : entries)
    (entry.first == 2 ? strong : weak).push_back(entry);

  REQUIRE(strong.size() == 2u);
  oneArch = {strong[0], weak[0], weak[1]};

  for (const auto &rejected : {weak, oneArch}) {
    const harness::Result result =
        setup.staple(app, setup.makeTicket(rejected));
    CHECK_EQ(result.status, 68);
    CHECK_CONTAINS(result.err, "not for this code");
    CHECK(!exists(ticketPath(app)));
  }

  const std::string file = ut::tmpDir() + "/strong.ticket";
  harness::writeBytes(file, setup.makeTicket(strong));
  const harness::Result result =
      setup.run({"staple", "-v", "--ticket", file, app});
  CHECK_EQ(result.status, 0);
  CHECK_CONTAINS(result.out, "does not name the CodeDirectory");

  // validate takes the same view of a ticket that is there.
  harness::writeBytes(ticketPath(app), setup.makeTicket(weak));
  CHECK_EQ(setup.run({"validate", app}).status, 66);
  harness::writeBytes(ticketPath(app), util::Bytes(10, 1));
  CHECK_EQ(setup.run({"validate", app}).status, 66);
}

TEST("a changed executable or Info.plist is not stapled") {
  const harness::Setup setup;

  for (const bool executable : {true, false}) {
    const std::string app = harness::makeApp(
        executable ? "Code" : "Plist", "universal");
    const util::Bytes ticket = setup.makeTicket(harness::entriesOfApp(app));
    const std::string path =
        app + (executable ? "/Contents/MacOS/Code" : "/Contents/Info.plist");
    util::Bytes data = harness::readBytes(path);

    // A byte of the code of the first architecture; a space behind the list.
    if (executable)
      data[4096 + 8000] ^= 1;
    else
      data.push_back(' ');

    harness::writeBytes(path, data, 0755);
    const harness::Result result = setup.staple(app, ticket);
    CHECK_EQ(result.status, 66);
    CHECK(!exists(ticketPath(app)));
    harness::writeBytes(ticketPath(app), ticket);
    CHECK_EQ(setup.run({"validate", app}).status, 66);
  }
}

TEST("bundles that are not signed or have another layout") {
  const harness::Setup setup;
  const std::string app = harness::makeApp("App", "arm64-exe");
  const util::Bytes ticket = setup.makeTicket(harness::entriesOfApp(app));

  // Removing the signature.
  harness::runCodesign({"--remove-signature", app});
  harness::Result result = setup.staple(app, ticket);
  CHECK_EQ(result.status, 66);
  CHECK_CONTAINS(result.err, "not signed");

  // No Contents/, no executable, a property list that is none.
  const std::string flat = ut::tmpDir() + "/Flat.app";
  REQUIRE(ut::writeFile(flat + "/Flat", "x"));
  CHECK_EQ(setup.run({"validate", flat}).status, 66);
  REQUIRE(platform::removeFile(app + "/Contents/MacOS/App"));
  result = setup.run({"validate", app});
  CHECK_EQ(result.status, 66);
  CHECK_CONTAINS(result.err, "main executable");
  REQUIRE(ut::writeFile(app + "/Contents/Info.plist", "junk"));
  CHECK_CONTAINS(setup.run({"validate", app}).err, "property list");
}

TEST("nothing below the bundle is followed as a symbolic link") {
  const harness::Setup setup;
  const std::string app = harness::makeApp("App", "arm64-exe");
  const util::Bytes ticket = setup.makeTicket(harness::entriesOfApp(app));

  const auto expectRefused = [&](const std::string &target) {
    CHECK_EQ(setup.staple(target, ticket).status, 73);
    CHECK_EQ(setup.run({"validate", target}).status, 66);
  };

  // The bundle itself, also with a slash behind it.
  const std::string link = ut::tmpDir() + "/Link.app";
  REQUIRE(ut::makeSymlink(app, link));
  expectRefused(link);
  expectRefused(link + "/");

  // The executable, Contents/MacOS and Contents.
  for (const char *part : {"Contents/MacOS/App", "Contents/MacOS",
                           "Contents"}) {
    const std::string path = app + "/" + part;
    REQUIRE(platform::renameFile(path, ut::tmpDir() + "/moved"));
    REQUIRE(ut::makeSymlink(ut::tmpDir() + "/moved", path));
    expectRefused(app);
    REQUIRE(platform::removeFile(path));
    REQUIRE(platform::renameFile(ut::tmpDir() + "/moved", path));
  }

  // The ticket: a link to a file, which stays as it is, and a dangling one.
  const std::string victim = ut::tmpDir() + "/victim";
  harness::writeBytes(victim, ticket);
  REQUIRE(ut::makeSymlink(victim, ticketPath(app)));
  expectRefused(app);
  CHECK(harness::readBytes(victim) == ticket);
  REQUIRE(platform::removeFile(ticketPath(app)));
  REQUIRE(ut::makeSymlink(ut::tmpDir() + "/absent", ticketPath(app)));
  expectRefused(app);
  CHECK(!exists(ut::tmpDir() + "/absent"));
}

TEST("only a writable ticket of one name is replaced") {
  const harness::Setup setup;
  const std::string app = harness::makeApp("App", "arm64-exe");
  const util::Bytes ticket = setup.makeTicket(harness::entriesOfApp(app));
  const std::string path = ticketPath(app);

  const auto expectKept = [&](const char *message) {
    const std::string before = harness::readText(path);
    const harness::Result result = setup.staple(app, ticket);
    CHECK_EQ(result.status, 73);
    CHECK_CONTAINS(result.err, message);
    CHECK_EQ(harness::readText(path), before);
  };

  REQUIRE(ut::writeFile(path, "a file of the application"));
  expectKept("is not a ticket");
  REQUIRE(ut::writeFile(path, "s8ch old"));
  REQUIRE(platform::makeHardLink(path, ut::tmpDir() + "/second"));
  expectKept("more than one name");
  REQUIRE(platform::removeFile(ut::tmpDir() + "/second"));
  REQUIRE(platform::setMode(path, 0444));
  expectKept("read-only");
  REQUIRE(platform::removeFile(path));
  REQUIRE(util::makeDirectory(path));
  CHECK_EQ(setup.staple(app, ticket).status, 73);
  REQUIRE(platform::removeDirectory(path));

  // A directory that cannot be written, unless the tests run as root.
  if (geteuid() != 0) {
    REQUIRE(platform::setMode(app + "/Contents", 0555));
    CHECK_EQ(setup.staple(app, ticket).status, 73);
    REQUIRE(platform::setMode(app + "/Contents", 0755));
    CHECK(!exists(path));
  }
}

TEST("a step that fails leaves the bundle as it was") {
  harness::Setup setup;
  const std::string app = harness::makeApp("App", "arm64-exe");
  const util::Bytes ticket = setup.makeTicket(harness::entriesOfApp(app));
  const std::vector<std::string> before = contentsOf(app);

  for (const char *step : {"create", "write", "check", "rename"}) {
    ut::Context context(step);
    setup.trust.onStep = [step](const char *current) {
      return std::string(current) != step;
    };
    CHECK_EQ(setup.staple(app, ticket).status, 73);
    CHECK(contentsOf(app) == before);
  }
}

TEST("a ticket place that changed since the bundle was opened is kept") {
  harness::Setup setup;
  const std::string app = harness::makeApp("App", "arm64-exe");
  const util::Bytes data = setup.makeTicket(harness::entriesOfApp(app));
  item::Ticket ticket;
  std::string reason;
  REQUIRE(item::readTicket(data, setup.trust, ticket, reason));

  // A file that appears, one that changes and one that goes.
  for (const char *change : {"appears", "changes", "goes"}) {
    ut::Context context(change);
    const std::string kind = change;
    platform::removeFile(ticketPath(app));

    if (kind != "appears")
      REQUIRE(ut::writeFile(ticketPath(app), "s8ch old"));

    item::Error error;
    const std::unique_ptr<item::Item> opened =
        item::openItem(app, true, error);
    REQUIRE(opened != nullptr);
    REQUIRE(opened->check(setup.trust, ticket.parsed.time, error));

    if (kind == "goes")
      REQUIRE(platform::removeFile(ticketPath(app)));
    else
      REQUIRE(ut::writeFile(ticketPath(app), "another file"));

    CHECK(!opened->write(ticket, setup.trust, error));
    CHECK_EQ(error.status, item::STATUS_CANNOT_WRITE);
    CHECK_CONTAINS(error.message, "changed while");

    if (kind == "goes")
      CHECK(!exists(ticketPath(app)));
    else
      CHECK_EQ(harness::readText(ticketPath(app)), "another file");
  }

  // The same between the writing of the new file and its rename.
  platform::removeFile(ticketPath(app));
  const std::vector<std::string> before = contentsOf(app);
  setup.trust.onStep = [&](const char *step) {
    if (std::string(step) == "rename")
      REQUIRE(ut::writeFile(ticketPath(app), "another file"));

    return true;
  };
  CHECK_EQ(setup.staple(app, data).status, 73);
  CHECK_EQ(harness::readText(ticketPath(app)), "another file");
  CHECK_EQ(contentsOf(app).size(), before.size() + 1);
}

TEST("the temporary file is removed from the directory that was opened") {
  harness::Setup setup;
  const std::string app = harness::makeApp("App", "arm64-exe");
  const util::Bytes ticket = setup.makeTicket(harness::entriesOfApp(app));
  const std::vector<std::string> before = contentsOf(app);
  const std::string moved = ut::tmpDir() + "/moved";
  setup.trust.onStep = [&](const char *step) {
    if (std::string(step) != "check")
      return true;

    REQUIRE(platform::renameFile(app + "/Contents", moved));
    return false;
  };
  CHECK_EQ(setup.staple(app, ticket).status, 73);
  REQUIRE(platform::renameFile(moved, app + "/Contents"));
  CHECK(contentsOf(app) == before);
}

TEST("a new ticket is readable by all, whatever the umask") {
  const harness::Setup setup;
  const std::string app = harness::makeApp("App", "arm64-exe");
  const util::Bytes ticket = setup.makeTicket(harness::entriesOfApp(app));
  const mode_t mask = umask(077);
  const harness::Result result = setup.staple(app, ticket);
  umask(mask);
  CHECK_EQ(result.status, 0);
  CHECK_EQ(modeOf(ticketPath(app)), 0644u);
}

TEST("a signal waits until the temporary file is gone") {
  harness::Setup setup;
  const std::string app = harness::makeApp("App", "arm64-exe");
  const util::Bytes ticket = setup.makeTicket(harness::entriesOfApp(app));
  const std::vector<std::string> before = contentsOf(app);
  const std::string file = ut::tmpDir() + "/t.ticket";
  harness::writeBytes(file, ticket);
  const pid_t child = fork();
  REQUIRE(child >= 0);

  if (child == 0) {
    setup.trust.onStep = [](const char *step) {
      if (std::string(step) == "check")
        raise(SIGTERM);

      return true;
    };
    setup.run({"staple", "--ticket", file, app});
    _exit(0);
  }

  int status = 0;
  REQUIRE(waitpid(child, &status, 0) == child);
  CHECK(WIFSIGNALED(status) && WTERMSIG(status) == SIGTERM);
  CHECK(contentsOf(app) == before);
}

TEST("a killed process leaves the old ticket and can staple again") {
  harness::Setup setup;
  const std::string app = harness::makeApp("App", "arm64-exe");
  const util::Bytes old = setup.makeTicket(harness::entriesOfApp(app));
  REQUIRE(setup.staple(app, old).status == 0);
  std::vector<harness::TicketEntry> more = harness::entriesOfApp(app);
  more.emplace_back(2, util::Bytes(20, 7));
  const util::Bytes newer = setup.makeTicket(more);
  const std::string file = ut::tmpDir() + "/t.ticket";
  harness::writeBytes(file, newer);

  for (const char *step : {"write", "check", "rename"}) {
    ut::Context context(step);
    const pid_t child = fork();
    REQUIRE(child >= 0);

    if (child == 0) {
      setup.trust.onStep = [step](const char *current) {
        if (std::string(current) == step)
          raise(SIGKILL);

        return true;
      };
      setup.run({"staple", "--ticket", file, app});
      _exit(0);
    }

    int status = 0;
    REQUIRE(waitpid(child, &status, 0) == child);
    CHECK(WIFSIGNALED(status) && WTERMSIG(status) == SIGKILL);
    CHECK(harness::readBytes(ticketPath(app)) == old);
    CHECK_EQ(setup.run({"validate", app}).status, 0);
  }

  CHECK_EQ(setup.staple(app, newer).status, 0);
  CHECK(harness::readBytes(ticketPath(app)) == newer);
}

TEST("a ticket of an application names its helpers too") {
  const harness::Setup setup;
  const std::string app = harness::makeApp("App", "arm64-exe");
  const std::string helper = harness::makeApp("Helper", "universal");
  std::vector<harness::TicketEntry> entries = harness::entriesOfApp(app);

  for (const harness::TicketEntry &entry : harness::entriesOfApp(helper))
    entries.push_back(entry);

  const util::Bytes ticket = setup.makeTicket(entries);
  CHECK_EQ(setup.staple(app, ticket).status, 0);
  CHECK_EQ(setup.staple(helper, ticket).status, 0);
  CHECK_EQ(setup.run({"validate", helper}).status, 0);
}
