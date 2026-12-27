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

#include "common/base/util/text.h"
#include "harness/notary-service.h"
#include "test-framework/files.h"
#include "test-framework/process.h"
#include "test-framework/test.h"

namespace {

const char *const Log =
    "{\n"
    "  \"logFormatVersion\": 1,\n"
    "  \"jobId\": \"2efe2717-52ef-43a5-96dc-0797e4ca1041\",\n"
    "  \"status\": \"Invalid\",\n"
    "  \"issues\": [\n"
    "    {\n"
    "      \"severity\": \"error\",\n"
    "      \"path\": \"a/\u00e9\",\n"
    "      \"code\": null\n"
    "    }\n"
    "  ]\n"
    "}\n";

} // unnamed namespace

TEST("log") {
  harness::NotaryService service;
  harness::Result result =
      service.run({"log", harness::SubmissionID, "--verbose"});
  CHECK_EQ(result.status, 0);
  CHECK_EQ(result.out, Log);
  CHECK_CONTAINS(result.err, "GET of the log from log.example.com: status ");
  CHECK_EQ(service.getRequests(), "logs 200\nlogfile 200\n");

  const std::string path = ut::tmpDir() + "/log.json";
  result = service.run({"log", harness::SubmissionID, path});
  CHECK_EQ(result.status, 0);
  CHECK_CONTAINS(result.out, "Successfully downloaded submission log\n"
                             "  id: 2efe2717-52ef-43a5-96dc-0797e4ca1041\n"
                             "  location: /");
  std::string text;
  REQUIRE(ut::readFile(path, text));
  CHECK_EQ(text, Log);

  result = service.run({"log", harness::SubmissionID, ut::tmpDir() + "/a/b"});
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.err, "notarytool: cannot write ");
}

TEST("a log of many files") {
  harness::NotaryService service({"logfile=long"});
  const harness::Result result = service.run({"log", harness::SubmissionID});
  CHECK_EQ(result.status, 0);
  CHECK_CONTAINS(result.out, "\"path\": \"a.zip/49999\",\n");
  CHECK_CONTAINS(result.out, "\"path\": \"a/\u00e9\",\n");
}

TEST("the address of the log expires") {
  harness::NotaryService service({"logfile=expired,500,ok"});
  CHECK_EQ(service.run({"log", harness::SubmissionID}).out, Log);
  // The server accepts only the newest address.
  CHECK_EQ(service.getRequests(), "logs 200\nlogfile 403\nlogs 200\n"
                                  "logfile 500\nlogs 200\nlogfile 200\n");
}

TEST("a log of another submission replaces no file") {
  harness::NotaryService service({"logfile=other"});
  const std::string path = ut::tmpDir() + "/log.json";
  REQUIRE(ut::writeFile(path, "old"));
  CHECK_EQ(service.run({"log", harness::SubmissionID, path}).status, 1);
  std::string text;
  REQUIRE(ut::readFile(path, text));
  CHECK_EQ(text, "old");
}

TEST("logs that cannot be read") {
  const struct {
    const char *answer;
    const char *error;
  } cases[] = {
      {"logs=404", "Apple has no log for this submission, or not yet (status"},
      {"logs=empty", "the answer does not have the documented form"},
      {"logs=other", "the answer does not have the documented form"},
      {"logs=http", "the answer does not have the documented form"},
      {"logfile=expired", "log.example.com: cannot get the log (status 403)"},
      {"logfile=redirect", "log.example.com: cannot get the log (status 307)"},
      {"logfile=broken", "log.example.com: the log is not JSON"},
      {"logfile=notutf8", "log.example.com: the log is not JSON"},
      {"logfile=zeros", "the log is not JSON or has more than 2000000 values"},
      {"logfile=other", "the log is not that of the submission"},
      {"logfile=null", "the log is not that of the submission"},
      {"logfile=empty", "the log is not that of the submission"},
      {"logfile=huge", "log.example.com: "},
      {"logfile=lost", "log.example.com: "},
  };

  for (const auto &test : cases) {
    ut::Context context(test.answer);
    ut::removeAll(ut::tmpDir() + "/notary");
    harness::NotaryService service({test.answer});
    const harness::Result result =
        service.run({"log", harness::SubmissionID, "--verbose"});
    CHECK_EQ(result.status, 1);
    CHECK_EQ(result.out, "");
    CHECK_CONTAINS(result.err, test.error);
  }
}
