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

#include <sys/wait.h>
#include <unistd.h>

#include "common/base/platform/platform.h"
#include "common/base/util/file.h"
#include "common/codesign/dmg/image.h"
#include "harness/fixtures.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

std::vector<uint32_t> slotsOf(const std::string &path) {
  const util::Bytes data = harness::readBytes(path);
  dmg::MemorySource source(data);
  dmg::Image image;
  std::vector<blob::Entry> entries;
  std::string error;
  REQUIRE(dmg::parseUdifImage(source, image, error));
  REQUIRE(dmg::readDiskImageBlobs(source, image, entries, error));
  std::vector<uint32_t> slots;

  for (const blob::Entry &entry : entries)
    slots.push_back(entry.type);

  return slots;
}

std::vector<std::string> filesOf(const std::string &directory) {
  std::vector<std::string> names;
  REQUIRE(util::listDirectory(directory, names));
  return names;
}

} // unnamed namespace

TEST("staple and validate a signed disk image") {
  const harness::Setup setup;
  const std::string image = harness::makeImage("a.dmg");
  const std::string unstapled = harness::readText(image);
  harness::Result result = setup.run({"validate", image});
  CHECK_EQ(result.status, 66);
  CHECK_CONTAINS(result.err, "has no ticket");

  const util::Bytes ticket = setup.makeTicket(harness::entriesOfImage(image));
  REQUIRE(platform::setMode(image, 0640));
  result = setup.staple(image, ticket);
  CHECK_EQ(result.status, 0);
  CHECK_EQ(result.out + result.err, "");
  CHECK(slotsOf(image).back() == 0x10002);
  // The data stays.
  CHECK_EQ(harness::readText(image).substr(0, 70000),
           unstapled.substr(0, 70000));
  platform::FileInfo first, second;
  REQUIRE(platform::getFileInfo(image, false, first));
  CHECK_EQ(first.mode, 0640u);
  harness::runCodesign({"--verify", image});
  CHECK_EQ(setup.run({"validate", image}).status, 0);

  const std::string stapled = harness::readText(image);
  CHECK_EQ(setup.staple(image, ticket).status, 0);
  REQUIRE(platform::getFileInfo(image, false, second));
  CHECK_EQ(first.file, second.file);
  CHECK_EQ(harness::readText(image), stapled);

  // Another ticket replaces the old one; back to the first one gives the
  // same bytes again.
  std::vector<harness::TicketEntry> more = harness::entriesOfImage(image);
  more.emplace_back(2, util::Bytes(20, 7));
  CHECK_EQ(setup.staple(image, setup.makeTicket(more)).status, 0);
  CHECK(harness::readText(image) != stapled);
  CHECK_EQ(setup.staple(image, ticket).status, 0);
  CHECK_EQ(harness::readText(image), stapled);
}

TEST("disk images that cannot be checked or were changed") {
  const harness::Setup setup;
  const std::string unsignedImage = harness::makeImage("u.dmg", false);
  const util::Bytes anyTicket = setup.makeTicket({{2, util::Bytes(20, 1)}});
  harness::Result result = setup.staple(unsignedImage, anyTicket);
  CHECK_EQ(result.status, 66);
  CHECK_CONTAINS(result.err, "not signed");

  const std::string image = harness::makeImage("a.dmg");
  const util::Bytes ticket = setup.makeTicket(harness::entriesOfImage(image));
  result = setup.staple(image, anyTicket);
  CHECK_EQ(result.status, 68);
  CHECK_CONTAINS(result.err, "not for this code");

  util::Bytes data = harness::readBytes(image);
  data[1000] ^= 1;
  harness::writeBytes(image, data);
  CHECK_EQ(setup.staple(image, ticket).status, 66);
  CHECK(harness::readBytes(image) == data);
}

TEST("disk images that are not replaced") {
  const harness::Setup setup;
  const std::string image = harness::makeImage("a.dmg");
  const util::Bytes ticket = setup.makeTicket(harness::entriesOfImage(image));
  const std::string before = harness::readText(image);
  const std::string link = ut::tmpDir() + "/link.dmg";
  REQUIRE(ut::makeSymlink(image, link));
  CHECK_EQ(setup.staple(link, ticket).status, 73);
  REQUIRE(platform::removeFile(link));
  REQUIRE(platform::makeHardLink(image, link));
  CHECK_EQ(setup.staple(image, ticket).status, 73);
  REQUIRE(platform::removeFile(link));
  REQUIRE(platform::setMode(image, 0444));
  CHECK_EQ(setup.staple(image, ticket).status, 73);
  REQUIRE(platform::setMode(image, 0644));
  CHECK_EQ(harness::readText(image), before);
  CHECK(!util::pathExists(link));
}

TEST("a step that fails or a kill leaves the disk image as it was") {
  harness::Setup setup;
  REQUIRE(ut::makeDirs(ut::tmpDir() + "/d"));
  const std::string made = harness::makeImage("a.dmg");
  const std::string image = ut::tmpDir() + "/d/a.dmg";
  REQUIRE(platform::renameFile(made, image));
  const util::Bytes ticket = setup.makeTicket(harness::entriesOfImage(image));
  const std::string before = harness::readText(image);
  const std::string file = ut::tmpDir() + "/t.ticket";
  harness::writeBytes(file, ticket);

  for (const char *step : {"create", "write", "check", "rename"}) {
    ut::Context context(step);
    setup.trust.onStep = [step](const char *current) {
      return std::string(current) != step;
    };
    CHECK_EQ(setup.run({"staple", "--ticket", file, image}).status, 73);
    CHECK_EQ(harness::readText(image), before);
    CHECK_EQ(filesOf(ut::tmpDir() + "/d").size(), 1u);
  }

  // A file that changes while it is read is not replaced: its content, its
  // mode or the number of its names.
  setup.trust.onStep = [&](const char *current) {
    if (std::string(current) == "check")
      harness::writeBytes(image, util::Bytes(10, 1));

    return true;
  };
  CHECK_EQ(setup.run({"staple", "--ticket", file, image}).status, 73);
  CHECK_EQ(harness::readText(image), std::string(10, 1));
  harness::writeBytes(image, util::toBytes(before));

  setup.trust.onStep = [&](const char *current) {
    if (std::string(current) == "check")
      REQUIRE(platform::setMode(image, 0600));

    return true;
  };
  CHECK_EQ(setup.run({"staple", "--ticket", file, image}).status, 73);
  CHECK_EQ(harness::readText(image), before);
  REQUIRE(platform::setMode(image, 0644));

  setup.trust.onStep = [&](const char *current) {
    if (std::string(current) == "check")
      REQUIRE(platform::makeHardLink(image, ut::tmpDir() + "/d/second"));

    return true;
  };
  CHECK_EQ(setup.run({"staple", "--ticket", file, image}).status, 73);
  CHECK_EQ(harness::readText(image), before);
  REQUIRE(platform::removeFile(ut::tmpDir() + "/d/second"));
  CHECK_EQ(filesOf(ut::tmpDir() + "/d").size(), 1u);

  const pid_t child = fork();
  REQUIRE(child >= 0);

  if (child == 0) {
    setup.trust.onStep = [](const char *current) {
      if (std::string(current) == "rename")
        raise(SIGKILL);

      return true;
    };
    setup.run({"staple", "--ticket", file, image});
    _exit(0);
  }

  int status = 0;
  REQUIRE(waitpid(child, &status, 0) == child);
  CHECK(WIFSIGNALED(status) && WTERMSIG(status) == SIGKILL);
  CHECK_EQ(harness::readText(image), before);
  setup.trust.onStep = nullptr;
  CHECK_EQ(setup.run({"staple", "--ticket", file, image}).status, 0);
  CHECK_EQ(setup.run({"validate", image}).status, 0);
}

TEST("a read-only disk image that has the ticket needs no writing") {
  const harness::Setup setup;
  const std::string image = harness::makeImage("a.dmg");
  const util::Bytes ticket = setup.makeTicket(harness::entriesOfImage(image));
  CHECK_EQ(setup.staple(image, ticket).status, 0);
  REQUIRE(platform::setMode(image, 0444));
  CHECK_EQ(setup.staple(image, ticket).status, 0);
}

TEST("a kill while the disk image is written leaves it as it was") {
  harness::Setup setup;
  REQUIRE(ut::makeDirs(ut::tmpDir() + "/d"));
  // More than two of the chunks in which the file is copied.
  const std::string made = harness::makeImage("a.dmg", true, 3 << 20);
  const std::string image = ut::tmpDir() + "/d/a.dmg";
  REQUIRE(platform::renameFile(made, image));
  const util::Bytes ticket = setup.makeTicket(harness::entriesOfImage(image));
  const std::string before = harness::readText(image);
  const std::string file = ut::tmpDir() + "/t.ticket";
  harness::writeBytes(file, ticket);
  const pid_t child = fork();
  REQUIRE(child >= 0);

  if (child == 0) {
    int writes = 0;
    setup.trust.onStep = [&writes](const char *current) {
      if (std::string(current) == "write" && ++writes == 2)
        raise(SIGKILL);

      return true;
    };
    setup.run({"staple", "--ticket", file, image});
    _exit(0);
  }

  int status = 0;
  REQUIRE(waitpid(child, &status, 0) == child);
  CHECK(WIFSIGNALED(status) && WTERMSIG(status) == SIGKILL);
  CHECK_EQ(harness::readText(image), before);

  // The temporary file has the first chunk and stays behind.
  const std::vector<std::string> names = filesOf(ut::tmpDir() + "/d");
  REQUIRE(names.size() == 2u);
  REQUIRE(names[0].compare(0, 9, ".stapler-") == 0);
  platform::FileInfo partial;
  REQUIRE(platform::getFileInfo(ut::tmpDir() + "/d/" + names[0], false,
                                partial));
  CHECK_EQ(partial.size, 1u << 20);
  CHECK_EQ(setup.staple(image, ticket).status, 0);
  CHECK_EQ(setup.run({"validate", image}).status, 0);
}

TEST("a disk image that changed since it was opened is not replaced") {
  const harness::Setup setup;
  const std::string image = harness::makeImage("a.dmg");
  item::Error error;
  item::Ticket ticket;
  std::string reason;
  REQUIRE(item::readTicket(setup.makeTicket(harness::entriesOfImage(image)),
                           setup.trust, ticket, reason));
  const std::unique_ptr<item::Item> opened =
      item::openItem(image, true, error);
  REQUIRE(opened != nullptr);
  REQUIRE(opened->check(setup.trust, ticket.parsed.time, error));
  util::Bytes changed = harness::readBytes(image);
  changed.push_back(0);
  harness::writeBytes(image, changed);
  CHECK(!opened->write(ticket, setup.trust, error));
  CHECK_EQ(error.status, item::STATUS_CANNOT_WRITE);
  CHECK(harness::readBytes(image) == changed);
}
