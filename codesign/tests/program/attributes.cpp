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

// Signatures in the extended attributes of files that are not Mach-O.

#include <sys/stat.h>

#include "common/base/platform/platform.h"
#include "common/base/util/bytes.h"
#include "common/base/util/file.h"
#include "common/crypto/crypto.h"
#include "common/tests/harness/certificates.h"
#include "harness/program.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

std::string writeScript(const std::string &name,
                        const std::string &content = "just text\n") {
  const std::string path = ut::tmpDir() + "/" + name;
  REQUIRE(ut::writeFile(path, content, 0755));

  if (!util::replaceFile(path, util::toBytes(content),
                         {{"org.example.test", {1}}}))
    SKIP("no extended attributes in the file system of the test");

  return path;
}

std::string hashAttribute(const std::string &path, const std::string &name) {
  util::Bytes data;

  if (!platform::getAttribute(path, "com.apple.cs." + name, data))
    return "none";

  return util::toHex(crypto::hash(crypto::SHA256, data)).substr(0, 16);
}

std::string run(const std::vector<std::string> &args, int status) {
  const ut::RunResult result = harness::runCodesign(args);
  CHECK_EQ(result.exitCode, status);
  return result.err;
}

const std::string NotSigned = ": code object is not signed at all\n";
const std::string Modified =
    ": invalid signature (code or signature have been modified)\n";

} // unnamed namespace

TEST("the attributes are those of Apple's codesign on macOS 26") {
  const std::string text = writeScript("a.txt");
  CHECK_EQ(run({"-s", "-", "-v", text}, 0),
           text + ": signed generic "
                  "[a-b4d92dc6b631767a7dd44d044b457f7a7316e69b]\n");
  CHECK_EQ(hashAttribute(text, "CodeDirectory"), "b2f1afac9ac8b080");
  CHECK_EQ(hashAttribute(text, "CodeRequirements"), "987920904eab650e");
  CHECK_EQ(hashAttribute(text, "CodeRequirements-1"), "f3bba7e13dc9567c");
  CHECK_EQ(hashAttribute(text, "CodeSignature"), "e3b0c44298fc1c14");

  const std::string archive = writeScript("l.a", "!<arch>\n");
  run({"-s", "-", archive}, 0);
  CHECK_EQ(hashAttribute(archive, "CodeDirectory"), "95155be02e71e2ec");
  CHECK_EQ(hashAttribute(archive, "CodeRequirements-1"), "ce7130a445a19d33");

  const std::string empty = writeScript("empty", "");
  run({"-s", "-", empty}, 0);
  CHECK_EQ(hashAttribute(empty, "CodeDirectory"), "766aabd10fbdc152");
  CHECK_EQ(hashAttribute(empty, "CodeRequirements-1"), "da1b496d4c758e80");
  run({"-v", empty}, 0);
}

TEST("sign, verify, display and unsign a script") {
  const std::string path = writeScript("s.sh");
  std::string content;
  CHECK_EQ(run({"-v", path}, 1), path + NotSigned);
  CHECK_EQ(run({"-d", path}, 1), path + NotSigned);
  CHECK_EQ(run({"--remove-signature", path}, 0), "");
  CHECK_EQ(run({"-s", "-", "--dryrun", path}, 0), "");
  CHECK_EQ(hashAttribute(path, "CodeDirectory"), "none");

  run({"-s", "-", "-i", "x.y", "-o", "runtime", path}, 0);
  REQUIRE(ut::readFile(path, content));
  CHECK_EQ(content, "just text\n");
  CHECK(util::isExecutable(path));
  CHECK_EQ(run({"-vv", path}, 0),
           path + ": valid on disk\n" + path +
               ": satisfies its Designated Requirement\n");
  CHECK_EQ(run({"-v", "-R=identifier other", path}, 3),
           "test-requirement: code failed to satisfy specified code "
           "requirement(s)\n");
  run({"-v", "-R=identifier \"x.y\"", path}, 0);
  CHECK_CONTAINS(run({"-dv", path}, 0),
                 "Identifier=x.y\nFormat=generic\nCodeDirectory v=20100 "
                 "size=148 flags=0x10002(adhoc,runtime) hashes=1+2 "
                 "location=embedded\n");

  // Signing again.
  CHECK_EQ(run({"-s", "-", path}, 1), path + ": is already signed\n");
  CHECK_EQ(run({"-s", "-", "-D", path + ".sig", path}, 0),
           path + ": not disturbing embedded signature\n");
  CHECK_EQ(run({"-fs", "-", "-v", "--preserve-metadata=identifier,flags",
                path}, 0),
           path + ": replacing existing signature\n" + path +
               ": signed generic [x.y]\n");
  CHECK_CONTAINS(run({"-dv", path}, 0), "flags=0x10002(adhoc,runtime)");

  // No blob of the old signature stays.
  run({"-fs", "-", "--digest-algorithm=sha1,sha256,sha384", path}, 0);
  CHECK(hashAttribute(path, "CodeRequirements-2") != "none");
  run({"-fs", "-", path}, 0);
  CHECK_EQ(hashAttribute(path, "CodeRequirements-2"), "none");
  run({"-v", path}, 0);

  CHECK_EQ(run({"--remove-signature", path}, 0), "");
  CHECK_EQ(hashAttribute(path, "CodeSignature"), "none");
  CHECK_EQ(run({"-v", path}, 1), path + NotSigned);
  util::Bytes data;
  CHECK(platform::getAttribute(path, "org.example.test", data));
}

TEST("a signed script that was changed") {
  const std::string path = writeScript("s.sh");
  run({"-s", "-", path}, 0);
  REQUIRE(ut::writeFile(path, "just next\n"));
  CHECK_EQ(run({"-v", path}, 1), path + Modified);
  REQUIRE(ut::writeFile(path, "just"));
  CHECK_EQ(run({"-v", path}, 1), path + Modified);
  REQUIRE(ut::writeFile(path, "just text\nmore\n"));
  CHECK_EQ(run({"-v", path}, 1),
           path + ": invalid or unsupported format for signature\n");

  // A damaged signature counts as none when signing and displaying.
  const util::Bytes data = util::toBytes(std::string("just text\n"));
  REQUIRE(util::replaceFile(path, data, {{"com.apple.cs.CodeDirectory", {0}}}));
  CHECK_EQ(run({"-v", path}, 1), path + Modified);
  CHECK_EQ(run({"-d", path}, 1), path + NotSigned);
  CHECK_EQ(run({"-s", "-", path}, 0), "");
  run({"-v", path}, 0);

  // Without a blob that the CodeDirectory covers.
  util::Bytes directory;
  REQUIRE(
      platform::getAttribute(path, "com.apple.cs.CodeDirectory", directory));
  REQUIRE(util::replaceFile(path, data,
                            {{"com.apple.cs.CodeDirectory", directory}}));
  CHECK_EQ(run({"-v", path}, 1), path + Modified);
}

TEST("a script with a certificate") {
  const auto pki = harness::makeTestPKI();
  const std::string path = writeScript("s.sh");
  const ut::RunResult result = harness::runCodesign(
      {"-s", pki.identityPEM, "--timestamp=none", path});

  // ext4 has no room for it, unless it was made with large attributes.
  if (result.exitCode) {
    CHECK_CONTAINS(result.err, path + ": cannot store the signature in "
                                      "extended attributes: ");
    CHECK_CONTAINS(result.err, "; use --detached\n");
    CHECK_EQ(run({"-v", path}, 1), path + NotSigned);
    return;
  }

  run({"-vv", path}, 0);
  CHECK_CONTAINS(run({"-dvv", path}, 0), "Authority=");
}
