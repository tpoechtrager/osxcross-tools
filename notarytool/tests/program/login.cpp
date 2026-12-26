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

#include "harness/notary-service.h"

#include <sys/stat.h>

#include "common/base/util/text.h"
#include "common/tests/harness/openssl.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

TEST("login with the key of a team") {
  harness::NotaryService service;
  const harness::Result result = service.run({"history"});
  CHECK_EQ(result.status, 0);
  CHECK_EQ(result.err, harness::UntestedNote);
}

TEST("login with the key of a person") {
  harness::NotaryService service({}, "");
  CHECK_EQ(service.run({"history"}).status, 0);
}

TEST("login with the variables") {
  harness::NotaryService service;
  const ut::ScopedEnv key("OSXCROSS_TOOLS_NOTARYTOOL_KEY_FILE",
                          service.key.c_str());
  const ut::ScopedEnv keyID("OSXCROSS_TOOLS_NOTARYTOOL_KEY_ID",
                            service.getLogin()[3].c_str());
  const ut::ScopedEnv issuer("OSXCROSS_TOOLS_NOTARYTOOL_ISSUER",
                             service.getLogin()[5].c_str());
  CHECK_EQ(service.runPlain({"history"}).status, 0);
  // Not mixed with the options.
  CHECK_EQ(service.runPlain({"history", "--key", service.key}).status, 64);
}

TEST("a key that others can read") {
  harness::NotaryService service;
  REQUIRE(chmod(service.key.c_str(), 0644) == 0);
  const harness::Result result = service.run({"history"});
  CHECK_EQ(result.status, 0);
  CHECK_CONTAINS(result.err, "notarytool: warning: other users may read ");
}

TEST("files that are not a key of App Store Connect") {
  harness::NotaryService service;
  const std::string text = ut::tmpDir() + "/text.p8";
  REQUIRE(ut::writeFile(text, "abc"));

  for (const std::string &path :
       {ut::tmpDir() + "/missing.p8", text, service.dir + "/ca.pem",
        service.dir + "/ca.key", harness::generateKey("ec:P-384", "384.p8")}) {
    ut::Context context(path);
    const harness::Result result =
        service.runPlain({"history", "--key", path, "--key-id", "A"});
    CHECK_EQ(result.status, 1);
    CHECK_CONTAINS(result.err, path);
    CHECK_CONTAINS(result.err, path == ut::tmpDir() + "/missing.p8"
                                   ? "cannot read the key"
                                   : "is not a private key of App Store");
  }

  CHECK_EQ(service.getRequests(), "");
}

TEST("a token that the server refuses is made again once") {
  harness::NotaryService service({"history=401,ok"});
  CHECK_EQ(service.run({"history"}).status, 0);
  CHECK_EQ(service.getRequests(), "history 401\nhistory 200\n");
}

TEST("a login that the server refuses") {
  harness::NotaryService service({"history=401"});
  const harness::Result result = service.run({"history"});
  CHECK_EQ(result.status, 1);
  CHECK_EQ(result.out, "");
  CHECK_EQ(result.err,
           std::string(harness::UntestedNote) +
               "notarytool: Apple refused the login. Check the key, its "
               "identifier and the issuer (status 401, ERROR_401: Text of the "
               "server.)\n");
  CHECK_EQ(service.getRequests(), "history 401\nhistory 401\n");
}

TEST("a refusal in plain text") {
  harness::NotaryService service({"history=unauthenticated"});
  const harness::Result result = service.run({"history"});
  CHECK_EQ(result.status, 1);
  CHECK_EQ(result.out, "");
  CHECK_EQ(result.err,
           std::string(harness::UntestedNote) +
               "notarytool: Apple refused the login. Check the key, its "
               "identifier and the issuer (status 401, Unauthenticated "
               "Request ID: ABCDEFGHIJKLMNOPQRSTUVWXYZ.0.0)\n");
  CHECK_EQ(service.getRequests(), "history 401\nhistory 401\n");
}

TEST("a refusal as a page in HTML has no text") {
  harness::NotaryService service({"history=html"});
  const harness::Result result = service.run({"history"});
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.err, "Apple's service refused the request (status "
                             "400)\n");
}

TEST("a long refusal in plain text is cut, but not its request ID") {
  harness::NotaryService service({"history=longtext"});
  const harness::Result result = service.run({"history"});
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.err, "(status 400, Refused \\x1b[31m word word ");
  CHECK_CONTAINS(result.err, "... Request ID: LONG123.0.0)\n");
  CHECK(result.err.size() < 800);
}

TEST("a refusal in plain text that repeats the token") {
  // run() looks for the secrets.
  harness::NotaryService service({"history=echotext"});
  const harness::Result result = service.run({"history"});
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.err, "authorization=Bearer [hidden] ");
}

TEST("a wrong clock is named") {
  harness::NotaryService service;
  service.clock.error = -1800;
  harness::Result result = service.run({"history"});
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.err, "The clock of this computer is ");
  CHECK_CONTAINS(result.err, " behind that of the server");
  service.clock.error = 1800;
  result = service.run({"history"});
  CHECK_CONTAINS(result.err, " ahead of that of the server");
}

TEST("--verbose shows the requests without secrets") {
  // run() looks for the secrets.
  harness::NotaryService service;
  const harness::Result result = service.run({"history", "--verbose"});
  CHECK_EQ(result.status, 0);
  CHECK_CONTAINS(result.err, "notarytool: GET https://appstoreconnect.apple."
                             "com/notary/v2/submissions: status 200 after ");
}

TEST("a server that repeats the token") {
  harness::NotaryService service({"history=echo"});
  const harness::Result result = service.run({"history", "--verbose"});
  CHECK_EQ(result.status, 1);
  CHECK_CONTAINS(result.err, "authorization=Bearer [hidden]");
}
