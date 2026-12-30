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

// "staple" without --ticket, with answers that are made here.

#include <cstring>

#include "common/base/platform/platform.h"
#include "common/base/util/file.h"
#include "harness/fixtures.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

// An item with the record that has to be asked for and its ticket.
struct Target {
  std::string path;
  std::string record;
  util::Bytes ticket;
  // Where the ticket goes, or the item itself.
  std::string changed;
};

Target makeTarget(harness::Setup &setup, const std::string &kind) {
  Target target;
  std::vector<harness::TicketEntry> entries;

  if (kind == "bundle") {
    target.path = harness::makeApp("App", "universal");
    target.changed = target.path + "/Contents/CodeResources";
    entries = harness::entriesOfApp(target.path);
  } else {
    target.path = harness::makeImage("a.dmg");
    target.changed = target.path;
    entries = harness::entriesOfImage(target.path);
  }

  target.record = harness::recordOf(entries, 2);
  target.ticket = setup.makeTicket(entries);
  return target;
}

std::string contentOf(const std::string &path) {
  return util::pathExists(path) ? harness::readText(path) : "absent";
}

} // unnamed namespace

TEST("staple fetches the ticket of a bundle and of a disk image") {
  for (const char *kind : {"bundle", "disk image"}) {
    ut::Context context(kind);
    harness::Setup setup;
    const Target target = makeTarget(setup, kind);
    setup.answer(200, harness::makeAnswer(target.record, target.ticket));
    harness::Result result = setup.run({"staple", "-v", target.path});
    CHECK_EQ(result.err, "");
    CHECK_EQ(result.status, 0);
    CHECK_CONTAINS(result.out, "record " + target.record);
    CHECK_EQ(setup.run({"validate", target.path}).status, 0);

    REQUIRE(setup.requests.size() == 1u);
    const http::Request &request = setup.requests.front();
    CHECK_EQ(request.method, "POST");
    CHECK(request.url.secure);
    CHECK_EQ(request.url.host, "api.apple-cloudkit.com");
    CHECK_EQ(request.url.port, "443");
    CHECK_EQ(request.url.path,
             "/database/1/com.apple.gk.ticket-delivery/production/public/"
             "records/lookup");
    CHECK_EQ(util::toString(request.body),
             "{\"records\":[{\"recordName\":\"" + target.record + "\"}]}");
    CHECK_EQ(request.maxResponseSize, 16u << 20);

    // The ticket that is there needs no writing, --ticket asks nobody and
    // neither does validate.
    platform::FileInfo first, second;
    REQUIRE(platform::getFileInfo(target.changed, false, first));
    CHECK_EQ(setup.run({"staple", target.path}).status, 0);
    REQUIRE(platform::getFileInfo(target.changed, false, second));
    CHECK_EQ(first.file, second.file);
    CHECK_EQ(setup.requests.size(), 2u);
    CHECK_EQ(setup.staple(target.path, target.ticket).status, 0);
    CHECK_EQ(setup.requests.size(), 2u);
  }
}

TEST("answers without a usable ticket change nothing") {
  harness::Setup setup;
  const Target target = makeTarget(setup, "disk image");
  const std::string before = contentOf(target.path);
  const std::string &record = target.record;
  const std::string start = "{\"records\":[{\"recordName\":\"" + record + "\"";
  const std::string good = harness::makeAnswer(record, target.ticket);
  const harness::TicketAuthority other =
      harness::makeTicketAuthority("forged");
  util::Bytes damaged = target.ticket;
  damaged[damaged.size() / 2] ^= 1;
  std::string many = "{\"records\":[],\"more\":[0";

  for (int i = 0; i < 2000; ++i)
    many += ",0";

  struct {
    int status;
    std::string body;
    const char *message;
  } const cases[] = {
      {200, start + ",\"serverErrorCode\":\"NOT_FOUND\"}]}",
       "has no ticket for this software"},
      {200, start + ",\"serverErrorCode\":\"THROTTLED\"}]}",
       "the error THROTTLED"},
      {200, start + ",\"serverErrorCode\":\"\\u001b[2J\"}]}",
       "cannot be read"},
      {500, "", "HTTP status 500"},
      {302, good, "HTTP status 302"},
      {200, "<html>", "cannot be read"},
      {200, good.substr(0, good.size() / 2), "cannot be read"},
      {200, "{\"records\":[]}", "cannot be read"},
      {200, many + "]}", "cannot be read"},
      {200, harness::makeAnswer("2/2/00", target.ticket), "cannot be read"},
      {200, start + "}]}", "cannot be read"},
      {200, start + ",\"fields\":{\"signedTicket\":{\"value\":\"!\"}}}]}",
       "cannot be read"},
      {200, harness::makeAnswer(record, util::Bytes()), "cannot be read"},
      {200, harness::makeAnswer(record, damaged), "is not valid"},
      {200,
       harness::makeAnswer(
           record, harness::signTicket(
                       other, harness::makeTicketPayload(
                                  harness::entriesOfImage(target.path),
                                  setup.trust.time))),
       "is not valid"},
      {200,
       harness::makeAnswer(record,
                           setup.makeTicket({{2, util::Bytes(20, 1)}})),
       "not for this code"},
  };

  for (const auto &entry : cases) {
    ut::Context context(entry.body.substr(0, 200));
    setup.answer(entry.status, entry.body);
    const harness::Result result = setup.run({"staple", target.path});
    CHECK_EQ(result.status, 68);
    CHECK_CONTAINS(result.err, entry.message);
    CHECK_EQ(contentOf(target.path), before);
  }
}

TEST("a ticket service that cannot be reached") {
  const harness::Setup setup;
  const std::string image = harness::makeImage("a.dmg");
  const std::string before = contentOf(image);
  const harness::Result result = setup.run({"staple", image});
  CHECK_EQ(result.status, 68);
  CHECK_CONTAINS(result.err, "cannot ask Apple's ticket service: no network");
  CHECK_EQ(contentOf(image), before);
}

TEST("nothing is asked for an item that cannot be stapled") {
  harness::Setup setup;
  setup.answer(500, "");
  const std::string unsignedImage = harness::makeImage("u.dmg", false);
  CHECK_EQ(setup.run({"staple", unsignedImage}).status, 66);

  const std::string image = harness::makeImage("a.dmg");
  util::Bytes data = harness::readBytes(image);
  data[1000] ^= 1;
  harness::writeBytes(image, data);
  CHECK_EQ(setup.run({"staple", image}).status, 66);
  CHECK_EQ(setup.run({"staple", "/nonexistent.app"}).status, 66);

  const std::string app = harness::makeApp("App", "arm64-exe");
  harness::runCodesign({"--remove-signature", app});
  CHECK_EQ(setup.run({"staple", app}).status, 66);
  CHECK_EQ(setup.requests.size(), 0u);
}
