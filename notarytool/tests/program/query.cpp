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
 *  exception for OpenSSL; see notarytool/COPYING.                     *
 ***********************************************************************/

// The commands info and history, and the failures of all requests to the API.

#include "common/base/json/json.h"
#include "common/base/plist/plist.h"
#include "common/base/util/text.h"
#include "harness/notary-service.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

TEST("info") {
  harness::NotaryService service({"status=ok,invalid,pending"});
  harness::Result result = service.run({"info", harness::SubmissionID});
  CHECK_EQ(result.status, 0);
  CHECK_EQ(result.out, "Successfully received submission info\n"
                       "  createdDate: 2022-06-08T01:38:09.498Z\n"
                       "  id: 2efe2717-52ef-43a5-96dc-0797e4ca1041\n"
                       "  name: OvernightTextEditor_11.6.8.zip\n"
                       "  status: Accepted\n");
  // The question was answered, whatever the answer is.
  result = service.run({"info", harness::SubmissionID});
  CHECK_EQ(result.status, 0);
  CHECK_CONTAINS(result.out, "  status: Invalid\n");
  result = service.run(
      {"info", "2EFE2717-52EF-43A5-96DC-0797E4CA1041", "-f", "json"});
  CHECK_EQ(result.out,
           "{\"createdDate\":\"2022-06-08T01:38:09.498Z\","
           "\"id\":\"2efe2717-52ef-43a5-96dc-0797e4ca1041\","
           "\"name\":\"OvernightTextEditor_11.6.8.zip\","
           "\"status\":\"In Progress\","
           "\"message\":\"Successfully received submission info\"}\n");
}

TEST("history") {
  harness::NotaryService service;
  harness::Result result = service.run({"history"});
  CHECK_EQ(result.status, 0);
  const std::string line = "    " + std::string(50, '-') + "\n";
  CHECK_EQ(result.out,
           "Successfully received submission history.\n  history\n" + line +
               "    createdDate: 2022-06-08T01:38:09.498Z\n"
               "    id: 2efe2717-52ef-43a5-96dc-0797e4ca1041\n"
               "    name: OvernightTextEditor_11.6.8.zip\n"
               "    status: Accepted\n" +
               line +
               "    createdDate: 2022-06-08T01:38:09.498Z\n"
               "    id: 38ce81cc-0bf7-454b-91ef-3f7395bf297b\n"
               "    name: caf\u00e9 \\x1b[31m\uffff.zip\n"
               "    status: Invalid\n");

  result = service.run({"history", "--output-format=json"});
  json::Value value;
  REQUIRE(json::parse(result.out, value));
  CHECK_EQ(value["history"].size(), 2u);
  CHECK_EQ(value["history"][1]["name"].string, "caf\u00e9 \x1b[31m\uffff.zip");

  result = service.run({"history", "-f", "plist"});
  CHECK(util::startsWith(result.out, "<?xml "));
  CHECK_CONTAINS(result.out, "<key>history</key>");
  // XML cannot have the control character and U+FFFF.
  CHECK_CONTAINS(result.out,
                 "<string>caf\u00e9 \ufffd[31m\ufffd.zip</string>");
}

TEST("failures that go away are tried again") {
  harness::NotaryService service({"status=500,lost,ok"});
  CHECK_EQ(service.run({"info", harness::SubmissionID}).status, 0);
  CHECK_EQ(service.getRequests(), "status 500\nstatus lost\nstatus 200\n");
  CHECK((service.clock.sleeps == std::vector<int>{2, 4}));
}

TEST("failures that stay") {
  const struct {
    const char *answer;
    const char *error;
    size_t requests;
  } cases[] = {
      {"400", "Apple's service refused the request (status 400, ERROR_400: ",
       1},
      {"403", "Apple refused the login. ", 1},
      {"apierror",
       "(status 403, This request is forbidden for security reasons: The API "
       "key in use does not allow this request)", 1},
      {"404", "Apple has no such submission of your team (status 404", 1},
      {"429", "too many requests with this key. Try again later", 3},
      {"429:20", "too many requests with this key", 3},
      {"429:3600", "too many requests with this key", 1},
      {"500", "Apple's service has a problem. Try again later (status", 3},
      {"redirect", "answered with a redirect, which is not followed", 1},
      {"broken", "the answer does not have the documented form", 1},
      {"notutf8", "the answer does not have the documented form", 1},
      {"empty", "the answer does not have the documented form", 1},
      {"huge", "appstoreconnect.apple.com: ", 0},
      {"lost", "appstoreconnect.apple.com: ", 3},
  };

  for (const auto &test : cases) {
    ut::Context context(test.answer);
    ut::removeAll(ut::tmpDir() + "/notary");
    harness::NotaryService service({"status=" + std::string(test.answer)});
    const harness::Result result =
        service.run({"info", harness::SubmissionID, "-f", "json"});
    CHECK_EQ(result.status, 1);
    CHECK_EQ(result.out, "");
    CHECK_CONTAINS(result.err, test.error);

    if (test.requests)
      CHECK_EQ(ut::splitLines(service.getRequests()).size(), test.requests);
  }
}

TEST("answers that repeat a secret") {
  for (const char *answer :
       {"token:name", "token:createdDate", "token:status"}) {
    ut::Context context(answer);
    ut::removeAll(ut::tmpDir() + "/notary");
    harness::NotaryService service({"status=" + std::string(answer),
                                    "history=" + std::string(answer)});

    for (const std::vector<std::string> &command :
         {std::vector<std::string>{"info", harness::SubmissionID},
          std::vector<std::string>{"wait", harness::SubmissionID,
                                   "--no-progress"},
          std::vector<std::string>{"history"},
          std::vector<std::string>{"history", "-f", "json"}}) {
      const harness::Result result = service.run(command);
      CHECK_EQ(result.status, 1);
      CHECK_EQ(result.out, "");
      CHECK_CONTAINS(result.err,
                     "the answer does not have the documented form");
    }
  }
}

TEST("no server in place of Apple without a proxy") {
  // The default of the tests, see harness/notary-service.cpp.
  harness::NotaryService service;
  std::vector<std::string> args = service.getLogin();
  args.insert(args.begin(), "history");
  program::Environment environment;
  environment.clock = &service.clock;
  const harness::Result result = harness::runNotarytool(args, environment);
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.err, "https_proxy");
  CHECK_EQ(service.getRequests(), "");
}

TEST("a root certificate that is not the one of the server") {
  harness::NotaryService service;
  std::string root;
  REQUIRE(ut::readFile(service.dir + "/other-ca.pem", root));
  REQUIRE(ut::writeFile(service.dir + "/ca.pem", root));
  const harness::Result result = service.run({"history"});
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.err, "certificate");
  CHECK_EQ(service.getRequests(), "");
}
