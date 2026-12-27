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

#include <numeric>

#include "harness/notary-service.h"
#include "test-framework/files.h"
#include "test-framework/process.h"
#include "test-framework/test.h"

namespace {

int getSum(const std::vector<int> &values) {
  return std::accumulate(values.begin(), values.end(), 0);
}

std::string repeat(const std::string &text, int count) {
  std::string result;

  while (count-- > 0)
    result += text;

  return result;
}

} // unnamed namespace

TEST("wait until a submission is accepted") {
  harness::NotaryService service({"status=pending,pending,other,ok"});
  const harness::Result result =
      service.run({"wait", harness::SubmissionID});
  CHECK_EQ(result.status, 0);
  CHECK_EQ(result.err, harness::UntestedNote);
  CHECK_EQ(result.out, "Waiting for processing to complete.\n"
                       "Current status: In Progress\n"
                       "Current status: Resting\n"
                       "Current status: Accepted\n"
                       "Processing complete\n"
                       "  id: 2efe2717-52ef-43a5-96dc-0797e4ca1041\n"
                       "  status: Accepted\n");
  CHECK((service.clock.sleeps == std::vector<int>{5, 5, 5}));
}

TEST("wait for a submission that is not accepted") {
  harness::NotaryService service({"status=invalid,rejected"});
  harness::Result result =
      service.run({"wait", harness::SubmissionID, "--no-progress"});
  CHECK_EQ(result.status, 1);
  CHECK_EQ(result.out, "Processing complete\n"
                       "  id: 2efe2717-52ef-43a5-96dc-0797e4ca1041\n"
                       "  status: Invalid\n");
  CHECK_CONTAINS(result.err, "See the reasons with 'notarytool log 2efe2717-");
  result = service.run({"wait", harness::SubmissionID, "-f", "json"});
  CHECK_EQ(result.status, 1);
  CHECK_EQ(result.out, "{\"id\":\"2efe2717-52ef-43a5-96dc-0797e4ca1041\","
                       "\"status\":\"Rejected\","
                       "\"message\":\"Processing complete\"}\n");
}

TEST("wait with --timeout") {
  harness::NotaryService service({"status=pending"});
  const harness::Result result =
      service.run({"wait", harness::SubmissionID, "--timeout", "2m"});
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.out,
                 "Current status: In Progress\n"
                 "Timeout of 120 second(s) was reached before processing "
                 "completed.\n"
                 "  id: 2efe2717-52ef-43a5-96dc-0797e4ca1041\n"
                 "  status: In Progress\n");
  // The requests take time, too.
  const int slept = getSum(service.clock.sleeps);
  CHECK(slept <= 120 && slept > 100);
}

TEST("no request after --timeout") {
  harness::NotaryService service({"status=pending,ok"});
  const harness::Result result =
      service.run({"wait", harness::SubmissionID, "--timeout", "1s"});
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.out, "Timeout of 1 second(s) was reached");
  CHECK_EQ(service.getRequests(), "status 200\n");
}

TEST("--timeout includes the renewal of the login") {
  harness::NotaryService service({"status=slow:401,slow"});
  const harness::Result result =
      service.run({"wait", harness::SubmissionID, "--timeout", "3s"});
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.err, "timed out");
}

TEST("the last request before the end of --timeout") {
  // The second request would be too late after the usual pause.
  harness::NotaryService service({"status=500,ok"});
  const harness::Result result =
      service.run({"wait", harness::SubmissionID, "--timeout", "8s"});
  CHECK_EQ(result.status, 0);
  CHECK((service.clock.sleeps == std::vector<int>{3}));
}

TEST("the login is renewed while waiting") {
  // The server refuses tokens that have ended.
  harness::NotaryService service(
      {"status=" + repeat("pending,", 200) + "ok"});
  const harness::Result result =
      service.run({"wait", harness::SubmissionID, "--verbose"});
  CHECK_EQ(result.status, 0);
  CHECK_NOT_CONTAINS(service.getRequests(), "401");
  CHECK(getSum(service.clock.sleeps) > 3600);
  size_t tokens = 0;

  for (const std::string &line : ut::splitLines(result.err))
    tokens += ut::contains(line, "made a new token for the key");

  CHECK(tokens >= 7 && tokens < 15);
}

TEST("failures while waiting") {
  harness::NotaryService service(
      {"status=pending,500,lost,429:90,401,pending,500,ok"});
  const harness::Result result = service.run({"wait", harness::SubmissionID});
  CHECK_EQ(result.status, 0);
  CHECK((service.clock.sleeps == std::vector<int>{5, 5, 10, 90, 15, 5}));
}

TEST("failures that end the waiting") {
  {
    harness::NotaryService service({"status=pending,500"});
    const harness::Result result =
        service.run({"wait", harness::SubmissionID});
    CHECK_EQ(result.status, 1);
    CHECK_CONTAINS(result.err, "Apple's service has a problem. ");
    CHECK_CONTAINS(result.err, ". Apple may still process the submission, see "
                               "'notarytool info 2efe2717-");
    CHECK_EQ(ut::splitLines(service.getRequests()).size(), 11u);
  }

  ut::removeAll(ut::tmpDir() + "/notary");
  harness::NotaryService service({"status=404"});
  CHECK_EQ(service.run({"wait", harness::SubmissionID}).status, 1);
  CHECK_EQ(service.getRequests(), "status 404\n");
}

TEST("a server that does not answer while waiting") {
  harness::NotaryService service({"status=silent"});
  const harness::Result result =
      service.run({"wait", harness::SubmissionID, "--timeout", "1"});
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.err, "timed out");
}
