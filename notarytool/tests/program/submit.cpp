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

#include <fstream>
#include <functional>

#include <sys/time.h>

#include "common/base/json/json.h"
#include "common/base/util/text.h"
#include "harness/notary-service.h"
#include "service/upload.h"
#include "test-framework/files.h"
#include "test-framework/process.h"
#include "test-framework/test.h"

namespace {

// Something with the marks of a ZIP archive.
std::string writeArchive(size_t size = 1000) {
  const std::string path = ut::tmpDir() + "/Test App.zip";
  REQUIRE(ut::writeFile(path, "PK\x03\x04" + std::string(size, 'x') +
                                  "PK\x05\x06" + std::string(18, '\0')));
  return path;
}

std::string readText(const std::string &path) {
  std::string text;
  REQUIRE(ut::readFile(path, text));
  return text;
}

} // unnamed namespace

TEST("submit") {
  harness::NotaryService service;
  // More than one block.
  const std::string path = writeArchive(3000000);
  const harness::Result result = service.run({"submit", path});
  CHECK_EQ(result.status, 0);
  CHECK_EQ(result.err,
           std::string(harness::UntestedNote) +
               "notarytool: note: only the format of the file was checked. "
               "Run 'notarytool check' on the software in it before\n");
  CHECK_CONTAINS(result.out,
                 "Conducting pre-submission checks for Test App.zip and "
                 "initiating connection to the Apple notary service...\n"
                 "Submission ID received\n"
                 "  id: 2efe2717-52ef-43a5-96dc-0797e4ca1041\n"
                 "Successfully uploaded file\n"
                 "  id: 2efe2717-52ef-43a5-96dc-0797e4ca1041\n"
                 "  path: /");
  CHECK_EQ(service.getRequests(), "submit 200\nupload 200\n");
  CHECK(service.read("upload.bin") == readText(path));

  json::Value body;
  REQUIRE(json::parse(service.read("submit.json"), body));
  CHECK_EQ(body.size(), 2u);
  CHECK_EQ(body["submissionName"].string, "Test App.zip");
  CHECK_EQ(body["sha256"].string.size(), 64u);
}

TEST("submit with --webhook and --verbose") {
  harness::NotaryService service;
  const harness::Result result =
      service.run({"submit", writeArchive(), "--webhook",
                   "https://example.com/a?key=mysecret", "--verbose"});
  CHECK_EQ(result.status, 0);
  CHECK_NOT_CONTAINS(result.out + result.err, "mysecret");
  CHECK_CONTAINS(result.err,
                 "PUT of the file to notary-submissions-prod.s3-accelerate."
                 "amazonaws.com: status 200 after ");
  json::Value body;
  REQUIRE(json::parse(service.read("submit.json"), body));
  CHECK_EQ(body["notifications"].size(), 1u);
  CHECK_EQ(body["notifications"][0]["channel"].string, "webhook");
  CHECK_EQ(body["notifications"][0]["target"].string,
           "https://example.com/a?key=mysecret");
}

TEST("submit with --no-s3-acceleration") {
  harness::NotaryService service;
  const harness::Result result = service.run(
      {"submit", writeArchive(), "--no-s3-acceleration", "--verbose"});
  CHECK_EQ(result.status, 0);
  CHECK_CONTAINS(result.err, "PUT of the file to notary-submissions-prod.s3."
                             "us-west-2.amazonaws.com: status 200 after ");
}

TEST("submit with --wait") {
  harness::NotaryService service({"status=pending,ok,invalid"});
  const std::string path = writeArchive();
  harness::Result result = service.run({"submit", path, "--wait"});
  CHECK_EQ(result.status, 0);
  CHECK_CONTAINS(result.out, "Successfully uploaded file\n");
  CHECK_CONTAINS(result.out, "Processing complete\n"
                             "  id: 2efe2717-52ef-43a5-96dc-0797e4ca1041\n"
                             "  status: Accepted\n");
  result = service.run({"submit", path, "--wait", "-f", "json"});
  CHECK_EQ(result.status, 1);
  CHECK_EQ(result.out, "{\"id\":\"2efe2717-52ef-43a5-96dc-0797e4ca1041\","
                       "\"status\":\"Invalid\","
                       "\"message\":\"Processing complete\"}\n");
}

TEST("a status that repeats the key of the upload") {
  harness::NotaryService service({"status=key:status,ok"});
  const harness::Result result =
      service.run({"submit", writeArchive(), "--wait"});
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.err, "the answer does not have the documented form");
}

TEST("submit with --output-format json and without --wait") {
  harness::NotaryService service;
  const harness::Result result =
      service.run({"submit", writeArchive(), "-f", "json"});
  CHECK_EQ(result.status, 0);
  json::Value value;
  REQUIRE(json::parse(result.out, value));
  CHECK_EQ(value["id"].string, harness::SubmissionID);
  CHECK_EQ(value["message"].string, "Successfully uploaded file");
}

TEST("a new submission is asked for only once") {
  const struct {
    const char *answer;
    const char *error;
  } cases[] = {
      {"500", "Apple's service has a problem. Try again later (status 500"},
      {"429", "too many requests with this key"},
      {"lost", ". Apple may have got the request, see 'notarytool history'"},
      {"redirect", "answered with a redirect, which is not followed"},
      {"broken", "the answer does not have the documented form"},
      // run() looks for the credentials.
      {"brokenerror", "has a problem. Try again later (status 500)\n"},
      {"brokentext", "has a problem. Try again later (status 500)\n"},
      {"empty", "the answer does not have the documented form"},
      {"shortkey", "the answer does not have the documented form"},
      {"bucket", "names the storage 'EXAMPLE-BUCKET', which this program does "
                 "not know. Nothing was uploaded. The submission 2efe2717-"},
  };
  const std::string path = writeArchive();

  for (const auto &test : cases) {
    ut::Context context(test.answer);
    ut::removeAll(ut::tmpDir() + "/notary");
    harness::NotaryService service({"submit=" + std::string(test.answer)});
    const harness::Result result = service.run({"submit", path, "--wait"});
    CHECK_EQ(result.status, 1);
    CHECK_CONTAINS(result.err, test.error);
    CHECK_EQ(ut::splitLines(service.getRequests()).size(), 1u);
  }
}

TEST("a token that has ended is no submission") {
  harness::NotaryService service({"submit=401,ok"});
  CHECK_EQ(service.run({"submit", writeArchive()}).status, 0);
  CHECK_EQ(service.getRequests(), "submit 401\nsubmit 200\nupload 200\n");
}

TEST("uploads that are repeated") {
  harness::NotaryService service({"upload=cut,503,ok"});
  const std::string path = writeArchive(3000000);
  CHECK_EQ(service.run({"submit", path}).status, 0);
  CHECK_CONTAINS(service.getRequests(), "upload 503\nupload 200\n");
  CHECK((service.clock.sleeps == std::vector<int>{5, 10}));
  CHECK(service.read("upload.bin") == readText(path));
}

TEST("uploads that fail") {
  const std::string id = harness::SubmissionID;
  const std::string known = "The submission " + id +
                            " has no software and cannot be used again\n";
  const std::string unknown = "Apple may have got the software of the "
                              "submission " + id + " in spite of that. Look "
                              "at it with 'notarytool info " + id + "' ";
  const struct {
    const char *answers;
    std::string error;
    std::string result;
    int status;
  } cases[] = {
      {"403", ".s3-accelerate.amazonaws.com refused the upload (status 403, "
              "Error403: Text of the server.). ", known, 1},
      {"echo", "Echo: ", known, 1},
      {"redirect", " refused the upload (status 307). ", known, 1},
      {"503", "(status 503, ", known, 1},
      {"cut", "", known, 1},
      {"500", "(status 500, ", unknown, 2},
      {"lost", "", unknown, 2},
      // The first attempt may have worked.
      {"lost,503", "(status 503, ", unknown, 2},
      {"500,403", "(status 403, ", unknown, 2},
  };
  // More than the buffers of the connection take.
  const std::string path = writeArchive(30000000);

  for (const auto &test : cases) {
    ut::Context context(test.answers);
    ut::removeAll(ut::tmpDir() + "/notary");
    harness::NotaryService service({"upload=" + std::string(test.answers)});
    const harness::Result result =
        service.run({"submit", path, "--wait", "--verbose"});
    CHECK_EQ(result.status, test.status);
    CHECK_CONTAINS(result.err, test.error);
    CHECK_CONTAINS(result.err, test.result);
    CHECK_NOT_CONTAINS(service.getRequests(), "status");
  }
}

TEST("a file that changes during the upload") {
  const std::string path = writeArchive(3000000);
  const std::string content = readText(path);
  const auto append = [&] {
    std::ofstream(path, std::ios::binary | std::ios::app) << "more";
  };
  // As if it was written again.
  const auto setTime = [&] {
    const timeval times[2] = {{1500000000, 0}, {1500000000, 0}};
    REQUIRE(utimes(path.c_str(), times) == 0);
  };
  const auto nothing = [](uint64_t) {};
  const struct {
    const char *name;
    const char *answers;
    std::function<void(service::FileState &)> before;
    std::function<void(uint64_t)> onProgress;
    const char *requests;
  } cases[] = {
      {"other contents", "ok",
       [](service::FileState &state) {
         state.hash[0] = state.hash[0] == '0' ? '1' : '0';
       },
       nothing, ""},
      {"larger before", "ok", [&](service::FileState &) { append(); },
       nothing, ""},
      {"larger meanwhile", "ok", [](service::FileState &) {},
       [&](uint64_t sent) {
         if (sent < 2000000)
           append();
       },
       ""},
      {"larger before the second attempt", "503,ok",
       [](service::FileState &) {},
       [&](uint64_t sent) {
         if (!sent)
           append();
       },
       "upload 503\n"},
      {"other time", "ok", [](service::FileState &) {},
       [&](uint64_t) { setTime(); }, ""},
  };

  for (const auto &test : cases) {
    ut::Context context(test.name);
    ut::removeAll(ut::tmpDir() + "/notary");
    REQUIRE(ut::writeFile(path, content));
    harness::NotaryService service({"upload=" + std::string(test.answers)});
    platform::FileReader file;
    REQUIRE(file.open(path));
    std::string error;
    service::FileState state;
    REQUIRE(service::hashFile(file, state, error));
    test.before(state);
    service::Failure failure;
    service::UploadTicket ticket;
    ticket.bucket = "notary-submissions-prod";
    ticket.object = std::string("prod/AROARQRX7CZS3PRF6ZA5L:") +
                    harness::SubmissionID;
    service.call([&] {
      CHECK(!service::upload(file, state, ticket, true, service.clock,
                             service::Log(nullptr), test.onProgress,
                             failure));
    });
    CHECK_EQ(failure.text, "the file was changed during the upload");
    CHECK_EQ(service.getRequests(), test.requests);
  }
}

TEST("a file that is larger than when it was opened") {
  const std::string path = writeArchive();
  platform::FileReader file;
  REQUIRE(file.open(path));
  std::ofstream(path, std::ios::binary | std::ios::app) << "more";
  service::FileState state;
  std::string error;
  CHECK(!service::hashFile(file, state, error));
  CHECK_EQ(error, "the file was changed while it was read");
}

TEST("the progress of an upload on a terminal") {
  harness::NotaryService service;
  service.isTerminal = true;
  const std::string path = writeArchive(3000000);
  CHECK_CONTAINS(service.run({"submit", path}).out,
                 "\rUpload progress: 100.0% (3.00 MB of 3.00 MB)   \n"
                 "Successfully uploaded file\n");
  CHECK_NOT_CONTAINS(service.run({"submit", path, "--no-progress"}).out,
                     "progress");
}

TEST("files that are not submitted") {
  harness::NotaryService service;
  const std::string dir = ut::tmpDir() + "/files/";
  const std::string koly = "koly" + std::string(508, '\0');
  const struct {
    const char *name;
    std::string content;
    const char *error;
  } cases[] = {
      {"text.txt", "abc", "Apple's service takes only ZIP archives, disk "
                          "images (.dmg) and signed installer packages"},
      {"half.zip", "PK\x03\x04" + std::string(100, 'x'),
       "the end of the ZIP archive is missing"},
      {"program", "\xcf\xfa\xed\xfe" + std::string(100, 'x'),
       ". Put the program into a ZIP archive"},
      {"empty.zip", "", "is empty"},
  };

  for (const auto &test : cases) {
    ut::Context context(test.name);
    REQUIRE(ut::writeFile(dir + test.name, test.content));
    const harness::Result result = service.run({"submit", dir + test.name});
    CHECK_EQ(result.status, 1);
    CHECK_CONTAINS(result.err, test.error);
  }

  CHECK_CONTAINS(service.run({"submit", ut::tmpDir()}).err, "is a directory");
  CHECK_CONTAINS(service.run({"submit", dir + "missing"}).err,
                 "/missing: No such file");
  CHECK_EQ(service.getRequests(), "");

  REQUIRE(ut::writeFile(dir + "a.dmg", std::string(1000, 'x') + koly));
  REQUIRE(ut::writeFile(dir + "a.pkg", "xar!" + std::string(100, 'x')));
  CHECK_EQ(service.run({"submit", dir + "a.dmg"}).status, 0);
  CHECK_EQ(service.run({"submit", dir + "a.pkg"}).status, 0);

  for (const char *option : {"--no-check", "--force"}) {
    const harness::Result result =
        service.run({"submit", dir + "text.txt", option});
    CHECK_EQ(result.status, 0);
    CHECK_EQ(result.err, harness::UntestedNote);
  }
}

TEST("submit with --timeout but without --wait") {
  harness::NotaryService service;
  const harness::Result result =
      service.run({"submit", writeArchive(), "--timeout", "5m"});
  CHECK_EQ(result.status, 0);
  CHECK_CONTAINS(result.err, "warning: --timeout has no effect");
}
