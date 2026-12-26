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

// Requirements on the command line: -r when signing and displaying, the
// designated requirement and -R when verifying.

#include <set>

#include "common/tests/harness/certificates.h"
#include "harness/bundles.h"
#include "harness/csverify.h"
#include "harness/program.h"
#include "harness/signatures.h"
#include "common/codesign/requirements/requirements.h"
#include "common/codesign/signature/slots.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

// Writes the blobs as an ad hoc signature that seals them.
void writeSealed(const std::string &path, std::vector<blob::Entry> blobs) {
  harness::editDirectory(blobs, [&](signature::CodeDirectory &directory) {
    directory.flags |= signature::FlagAdhoc;
    directory.specialSlots.clear();

    for (const blob::Entry &entry : blobs) {
      if (entry.type == 0 ||
          entry.type >= signature::SlotAlternateCodeDirectories)
        continue;

      directory.specialSlots.resize(entry.type);
      directory.specialSlots.back() =
          signature::hashData(directory.hashType, entry.payload.data(),
                              entry.payload.size());
    }
  });
  harness::setBlob(blobs, signature::SlotSignature,
                   blob::make(blob::MagicBlobWrapper, util::Bytes()));
  harness::writeBlobs(path, blobs);
}

} // unnamed namespace

TEST("explicit requirements, displayed and checked") {
  const std::string path = harness::copyMachO("arm64-exe", "tool");
  ut::RunResult result = harness::runCodesign(
      {"-s", "-", "-i", "tool.id",
       "-r=designated => identifier tool.id and info[x] absent", path});
  CHECK_EQ(result.exitCode, 0);

  result = harness::runCodesign({"-d", "-r-", path});
  CHECK_EQ(result.out, "designated => identifier \"tool.id\" and info[x] "
                       "absent \n");

  result = harness::runCodesign({"-vv", path});
  CHECK_EQ(result.exitCode, 0);
  CHECK_EQ(result.err, path + ": valid on disk\n" + path +
                           ": satisfies its Designated Requirement\n");

  result = harness::runCodesign({"-v", "-R=identifier tool.id", "-v", path});
  CHECK_EQ(result.exitCode, 0);
  CHECK_CONTAINS(result.err, path + ": explicit requirement satisfied\n");

  result = harness::runCodesign({"-v", "-R", "=identifier other", path});
  CHECK_EQ(result.exitCode, 3);
  // Measured with Apple's codesign on macOS 26: without the path.
  CHECK_EQ(result.err, "test-requirement: code failed to satisfy specified "
                       "code requirement(s)\n");

  // A file with text, and one with the compiled form.
  REQUIRE(ut::writeFile(ut::tmpDir() + "/req.txt", "identifier other\n"));
  result = harness::runCodesign(
      {"-f", "-s", "-", "-r", ut::tmpDir() + "/req.txt", path});
  CHECK_EQ(result.exitCode, 0);
  // Apple's codesign on macOS 26 checks the designated requirement only
  // from -vv on.
  result = harness::runCodesign({"-v", path});
  CHECK_EQ(result.exitCode, 0);
  CHECK_EQ(result.err, "");
  result = harness::runCodesign({"-vv", path});
  CHECK_EQ(result.exitCode, 3);
  CHECK_EQ(result.err, path + ": valid on disk\n" + path +
                           ": does not satisfy its designated "
                           "Requirement\n");

  util::Bytes blob;
  std::string error;
  REQUIRE(requirements::compile(
      "designated => cdhash H\"" + std::string(40, '0') + "\"", blob, error));
  REQUIRE(ut::writeFile(ut::tmpDir() + "/req.bin", util::toString(blob)));
  result = harness::runCodesign(
      {"-f", "-s", "-", "-r", ut::tmpDir() + "/req.bin", path});
  CHECK_EQ(result.exitCode, 0);
  CHECK_EQ(harness::checkSignature(path).get("0.requirements"),
           util::toHex(blob));

  result = harness::runCodesign({"-f", "-s", "-", "-r=bogus", path});
  CHECK_EQ(result.exitCode, 1);
  CHECK_CONTAINS(result.err, "invalid requirement: ");
}

TEST("without requirements, the CDHash designates the code") {
  const std::string path = harness::copyMachO("universal", "fat");
  REQUIRE(harness::runCodesign({"-s", "-", path}).exitCode == 0);
  const harness::SignatureCheck check = harness::checkSignature(path);

  // The CDHash of the native architecture comes first; the file has x86_64,
  // then arm64.
#if defined(__aarch64__) || defined(__arm__)
  const std::string native = "1.cd0.cdhash", other = "0.cd0.cdhash";
#else
  const std::string native = "0.cd0.cdhash", other = "1.cd0.cdhash";
#endif
  ut::RunResult result = harness::runCodesign({"-d", "-r-", path});
  CHECK_EQ(result.out, "# designated => cdhash H\"" + check.get(native) +
                           "\" or cdhash H\"" + check.get(other) + "\"\n");

  // As on macOS 26, -a selects the requirement, too.
  std::set<std::string> shown;

  for (const char *arch : {"x86_64", "arm64"})
    shown.insert(harness::runCodesign({"-d", "-r-", "-a", arch, path}).out);

  CHECK(shown ==
        (std::set<std::string>{
            "# designated => cdhash H\"" + check.get("0.cd0.cdhash") + "\"\n",
            "# designated => cdhash H\"" + check.get("1.cd0.cdhash") +
                "\"\n"}));

  const std::string first = "cdhash H\"" + check.get("0.cd0.cdhash") + "\"";
  CHECK_EQ(harness::runCodesign({"-v", "-R=" + first, path}).exitCode, 3);
  CHECK_EQ(harness::runCodesign({"-v",
                                 "-R=" + first + " or cdhash H\"" +
                                     check.get("1.cd0.cdhash") + "\"",
                                 path})
               .exitCode,
           0);
}

TEST("-R holds for every architecture") {
  // As with Apple's codesign on macOS 26, but it checks the designated
  // requirement only for the native architecture.
  const std::string arm = harness::copyMachO("arm64-exe", "arm");
  const std::string x86 = harness::copyMachO("x86_64-exe", "x86");
  const std::string path = ut::tmpDir() + "/universal";
  REQUIRE(harness::runCodesign({"-s", "-", "-i", "one", arm}).exitCode == 0);
  REQUIRE(harness::runCodesign({"-s", "-", "-i", "two", x86}).exitCode == 0);

  for (bool armFirst : {true, false}) {
    ut::Context context(armFirst ? "arm64 first" : "x86_64 first");
    harness::writeUniversal(path, armFirst
                                      ? std::vector<std::string>{arm, x86}
                                      : std::vector<std::string>{x86, arm});
    CHECK_EQ(harness::runCodesign({"-vv", path}).exitCode, 0);

    for (const char *identifier : {"one", "two"}) {
      const std::string test = "-R=identifier " + std::string(identifier);
      const ut::RunResult result = harness::runCodesign({"-v", test, path});
      CHECK_EQ(result.exitCode, 3);
      CHECK_EQ(result.err, "test-requirement: code failed to satisfy "
                           "specified code requirement(s)\n");
    }

    CHECK_EQ(harness::runCodesign({"-v", "-R=identifier one", "-a", "arm64",
                                   path})
                 .exitCode,
             0);
    CHECK_EQ(harness::runCodesign({"-v", "-R=identifier one or identifier "
                                         "two",
                                   path})
                 .exitCode,
             0);
  }
}

TEST("the architectures must have one team ID") {
  // Measured with Apple's codesign on macOS 26.
  const std::string arm = harness::copyMachO("arm64-exe", "arm");
  const std::string x86 = harness::copyMachO("x86_64-exe", "x86");
  const std::string path = ut::tmpDir() + "/universal";
  const auto setTeam = [](const std::string &file, const std::string &team) {
    // The blobs need the room of a signature with the empty CMS blob.
    std::vector<blob::Entry> blobs = harness::readBlobs(file);
    harness::editDirectory(blobs, [&](signature::CodeDirectory &directory) {
      directory.version = signature::VersionExecSegment;
      directory.teamID = team;
    });
    harness::writeBlobs(file, blobs);
  };

  for (const std::string &file : {arm, x86})
    REQUIRE(harness::runCodesign({"-s", "-", "-i", "one", file}).exitCode ==
            0);

  setTeam(arm, "TEAM000001");
  REQUIRE(harness::runCodesign({"-v", arm}).exitCode == 0);

  for (const char *team : {"TEAM000001", "TEAM000002", ""}) {
    ut::Context context(team);

    if (*team)
      setTeam(x86, team);
    else
      REQUIRE(harness::runCodesign({"-f", "-s", "-", "-i", "one", x86})
                  .exitCode == 0);

    harness::writeUniversal(path, {arm, x86});
    const ut::RunResult result = harness::runCodesign({"-v", path});
    const bool same = team == std::string("TEAM000001");
    CHECK_EQ(result.exitCode, same ? 0 : 1);
    CHECK_EQ(result.err, same ? std::string()
                              : path + ": invalid or unsupported format for "
                                       "signature\n");
    CHECK_EQ(harness::runCodesign({"-v", "-a", "arm64", path}).exitCode, 0);
  }
}

TEST("the platform of a requirement is that of the CodeDirectory") {
  // As with Apple's codesign on macOS 26. arm64-ios is built for platform 2.
  const std::string path = harness::copyMachO("arm64-ios", "tool");
  REQUIRE(harness::runCodesign({"-s", "-", path}).exitCode == 0);
  CHECK_EQ(harness::runCodesign({"-v", "-R=platform = 0", path}).exitCode, 0);
  CHECK_EQ(harness::runCodesign({"-v", "-R=platform = 2", path}).exitCode, 3);

  std::vector<blob::Entry> blobs = harness::readBlobs(path);
  harness::editDirectory(blobs, [](signature::CodeDirectory &directory) {
    directory.platform = 16;
  });
  harness::writeBlobs(path, blobs);
  CHECK_EQ(harness::runCodesign({"-v", "-R=platform = 16", path}).exitCode, 0);
  CHECK_EQ(harness::runCodesign({"-v", "-R=platform = 0", path}).exitCode, 3);
}

TEST("code with damaged entitlements satisfies no requirement") {
  // The results of codesign on macOS 26.
  const std::string path = harness::copyMachO("arm64-exe", "tool");
  const std::string file = ut::tmpDir() + "/entitlements";
  REQUIRE(ut::writeFile(file, "<plist version=\"1.0\"><dict><key>a</key>"
                              "<true/></dict></plist>"));
  REQUIRE(harness::runCodesign({"-s", "-", "-i", "tool", "--entitlements",
                                file, path})
              .exitCode == 0);
  const std::vector<blob::Entry> blobs = harness::readBlobs(path);
  const util::Bytes junk = util::toBytes(std::string("junk"));
  const blob::Entry xml = {signature::SlotEntitlements,
                           blob::make(blob::MagicEntitlements, junk)};
  const blob::Entry der = {signature::SlotDEREntitlements,
                           blob::make(blob::MagicDEREntitlements, junk)};
  // The slot that is removed, the damaged blobs and the exit statuses for the
  // identifier and for the entitlement.
  const struct {
    uint32_t removed;
    std::vector<blob::Entry> changed;
    int identifier, entitlement;
  } cases[] = {
      {0, {}, 0, 0},
      {signature::SlotDEREntitlements, {}, 0, 0},
      {0, {xml}, 0, 0},
      {0, {der}, 3, 3},
      {signature::SlotDEREntitlements, {xml}, 3, 3},
      {0,
       {{signature::SlotDEREntitlements,
         blob::make(blob::MagicEntitlements, junk)}},
       0,
       3},
  };

  for (const auto &test : cases) {
    ut::Context context(std::to_string(&test - cases));
    std::vector<blob::Entry> changed;

    for (const blob::Entry &entry : blobs) {
      if (!test.removed || entry.type != test.removed)
        changed.push_back(entry);
    }

    for (const blob::Entry &entry : test.changed)
      harness::setBlob(changed, entry.type, entry.payload);

    writeSealed(path, changed);
    CHECK_EQ(harness::runCodesign({"-v", path}).exitCode, 0);
    CHECK_EQ(harness::runCodesign({"-vv", path}).exitCode, test.identifier);
    CHECK_EQ(harness::runCodesign({"-v", "-R=identifier tool", path}).exitCode,
             test.identifier);
    CHECK_EQ(harness::runCodesign({"-v", "-R=entitlement[a] exists", path})
                 .exitCode,
             test.entitlement);
  }
}

TEST("-r refuses an empty or damaged requirement") {
  const std::string path = harness::copyMachO("arm64-exe", "tool");
  const std::string file = ut::tmpDir() + "/requirement";
  std::string original;
  REQUIRE(ut::readFile(path, original));

  // An empty text, an empty file and a blob whose length is too large.
  const std::string blob("\xfa\xde\x0c\x01\x00\x00\x00\x64\x00\x00\x00\x00",
                         12);

  for (const std::string &content : {std::string(), blob}) {
    REQUIRE(ut::writeFile(file, content));

    for (const std::string &argument : {std::string("-r="),
                                        "-r" + file}) {
      ut::Context context(argument);
      const ut::RunResult result =
          harness::runCodesign({"-f", "-s", "-", argument, path});
      CHECK_EQ(result.exitCode, 1);
      std::string data;
      REQUIRE(ut::readFile(path, data));
      CHECK(data == original);
    }
  }

  // Apple's codesign accepts data after the blob; it is not written.
  REQUIRE(ut::writeFile(
      file,
      std::string("\xfa\xde\x0c\x01\x00\x00\x00\x0c\x00\x00\x00\x00", 12) +
          "junk"));
  REQUIRE(harness::runCodesign({"-f", "-s", "-", "-r", file, path})
              .exitCode == 0);
  CHECK_EQ(harness::runCodesign({"-v", path}).exitCode, 0);
}

TEST("--preserve-metadata refuses a damaged requirement set") {
  // Such as codesign once wrote for an empty -r.
  const std::string pki = harness::makeApplePKI();
  const std::string path = harness::copyMachO("arm64-exe", "tool");
  REQUIRE(harness::runCodesign({"-s", pki + "/developer-id-identity.pem",
                                "--timestamp=none", path})
              .exitCode == 0);
  const std::vector<blob::Entry> blobs = harness::readBlobs(path);
  util::Bytes operation = blob::make(blob::MagicRequirement,
                                     {0, 0, 0, 1, 0, 0, 0, 0x77});

  for (const util::Bytes &set :
       {blob::make(blob::MagicRequirements, {0, 0, 0, 5}),
        blob::make(blob::MagicRequirement, {0, 0, 0, 0}),
        blob::makeSuperBlob(blob::MagicRequirements,
                            {{requirements::TypeDesignated, operation}})}) {
    ut::Context context(util::toHex(set));
    std::vector<blob::Entry> changed = blobs;
    harness::setBlob(changed, signature::SlotRequirements, set);
    writeSealed(path, changed);
    REQUIRE(harness::runCodesign({"-v", path}).exitCode == 0);
    std::string before, after;
    REQUIRE(ut::readFile(path, before));

    for (const std::string &identity :
         {std::string("-"), pki + "/developer-id-identity.pem"}) {
      const ut::RunResult result = harness::runCodesign(
          {"-f", "-s", identity, "--timestamp=none",
           "--preserve-metadata=requirements", path});
      CHECK_EQ(result.exitCode, 1);
      CHECK_CONTAINS(result.err, "invalid or corrupted code requirement(s)");
    }

    REQUIRE(ut::readFile(path, after));
    CHECK(before == after);
  }
}

TEST("the designated requirement of an identifier with a backslash") {
  const std::string pki = harness::makeApplePKI();
  const std::string path = harness::copyMachO("arm64-exe", "tool");
  const ut::RunResult result = harness::runCodesign(
      {"-f", "-s", pki + "/developer-id-identity.pem", "--timestamp=none",
       "-i", "a\\b", path});
  REQUIRE(result.exitCode == 0);
  CHECK_EQ(harness::runCodesign({"-v", path}).exitCode, 0);
  CHECK_CONTAINS(harness::runCodesign({"-d", "-r-", path}).out,
                 "identifier \"a\\\\b\"");
}

TEST("a set without a designated requirement gets the signer's") {
  const std::string pki = harness::makeApplePKI();
  const std::string identity = pki + "/developer-id-identity.pem";
  const std::string path = harness::copyMachO("arm64-exe", "tool");
  const auto sign = [&](const std::vector<std::string> &extra) {
    std::vector<std::string> arguments = {"-f", "-s", identity,
                                          "--timestamp=none"};
    arguments.insert(arguments.end(), extra.begin(), extra.end());
    arguments.push_back(path);
    REQUIRE(harness::runCodesign(arguments).exitCode == 0);
    return harness::runCodesign({"-d", "-r-", path}).out;
  };

  const std::string own = sign({});
  REQUIRE(own.compare(0, 14, "designated => ") == 0);
  // The entries in the order of their types.
  CHECK_EQ(sign({"-r=library => anchor apple\nhost => anchor apple"}),
           "host => anchor apple\n" + own + "library => anchor apple\n");
  CHECK_EQ(sign({"-r=designated => anchor apple"}),
           "designated => anchor apple\n");

  REQUIRE(harness::runCodesign({"-f", "-s", "-", "-i", "tool", path})
              .exitCode == 0);
  CHECK_EQ(sign({"--preserve-metadata=requirements,identifier"}), own);
}

TEST("$self.identifier in a requirement") {
  const std::string path = harness::copyMachO("arm64-exe", "tool");
  REQUIRE(harness::runCodesign({"-s", "-", "-i", "my.id",
                                "-r=designated => identifier $self.identifier",
                                path})
              .exitCode == 0);
  CHECK_EQ(harness::runCodesign({"-d", "-r-", path}).out,
           "designated => identifier \"my.id\"\n");

  // Not in -R, where it is a string like any other.
  REQUIRE(harness::runCodesign({"-f", "-s", "-", "-i", "self", path})
              .exitCode == 0);
  CHECK_EQ(harness::runCodesign(
               {"-v", "-R=identifier \"$self.identifier\"", path})
               .exitCode,
           3);
  CHECK_EQ(harness::runCodesign({"-v", "-R=identifier $self.identifier", path})
               .exitCode,
           1);

  // Every piece of code gets its own.
  const std::string app = harness::makeMacApp();
  REQUIRE(harness::runCodesign(
              {"-s", "-", "--deep",
               "-r=designated => identifier \"$self.identifier\"", app})
              .exitCode == 0);
  CHECK_EQ(harness::runCodesign({"-d", "-r-", app}).out,
           "designated => identifier \"com.example.app\"\n");
  CHECK_EQ(harness::runCodesign(
               {"-d", "-r-", app + "/Contents/Frameworks/Lib.framework"})
               .out,
           "designated => identifier \"com.example.lib\"\n");
}

TEST("digest algorithms in another order with a certificate") {
  const std::string pki = harness::makeApplePKI();
  const std::string path = harness::copyMachO("arm64-exe", "tool");

  for (const char *digests : {"sha256,sha1", "sha384,sha256,sha384"}) {
    ut::Context context(digests);
    REQUIRE(harness::runCodesign(
                {"-f", "-s", pki + "/developer-id-identity.pem",
                 "--timestamp=none",
                 std::string("--digest-algorithm=") + digests, path})
                .exitCode == 0);
    CHECK_EQ(harness::runCodesign({"-v", path}).exitCode, 0);
  }
}

TEST("-r- and -R- read the standard input once") {
  const std::string a = harness::copyMachO("arm64-exe", "a");
  const std::string b = harness::copyMachO("arm64-exe", "b");
  const std::vector<std::string> env;
  const std::string designated = "designated => identifier \"stdin.x\"\n";

  ut::RunResult result =
      harness::runCodesign({"-s", "-", "-i", "a", "-r-", a, b}, env,
                           designated);
  CHECK_EQ(result.exitCode, 0);

  for (const std::string &path : {a, b}) {
    ut::Context context(path);
    CHECK_EQ(harness::runCodesign({"-d", "-r-", path}).out, designated);
  }

  result = harness::runCodesign({"-v", "-R-", a, b}, env,
                                "identifier \"a\"");
  CHECK_EQ(result.exitCode, 0);
  result = harness::runCodesign({"-v", "-R", "-", a}, env,
                                "identifier \"b\"");
  CHECK_EQ(result.exitCode, 3);
  result = harness::runCodesign({"-v", "-R=-", a}, env, "identifier \"a\"");
  CHECK_EQ(result.exitCode, 1);
  CHECK_EQ(harness::runCodesign({"-v", "-R-", a}).exitCode, 1);
  CHECK_EQ(harness::runCodesign({"-fs", "-", "-r-", a}).exitCode, 1);
}

TEST("-R names the terms that only macOS can check") {
  const std::string path = harness::copyMachO("arm64-exe", "tool");
  REQUIRE(harness::runCodesign({"-s", "-", "-i", "tool", path}).exitCode == 0);
  const std::string failed = "test-requirement: code failed to satisfy "
                             "specified code requirement(s)\n";
  const auto note = [](const std::string &term) {
    return "test-requirement: cannot check \"" + term +
           "\" on this system, so it counts as not satisfied\n";
  };

  const struct {
    const char *requirement;
    const char *term;
  } cases[] = {
      {"=notarized", "notarized"},
      {"=legacy", "legacy"},
      {"=anchor trusted", "anchor trusted"},
      {"=certificate leaf trusted", "trusted"},
      {"=anchor apple named", "a named anchor"},
      {"=(foo)", "a named requirement"},
  };

  for (const auto &entry : cases) {
    ut::Context context(entry.requirement);
    const ut::RunResult result = harness::runCodesign(
        {"-v", std::string("-R") + entry.requirement, path});
    CHECK_EQ(result.exitCode, 3);
    CHECK_EQ(result.err, note(entry.term) + failed);
  }

  const ut::RunResult result = harness::runCodesign(
      {"-v", "-R=notarized or identifier \"tool\"", path});
  CHECK_EQ(result.exitCode, 0);
  CHECK_EQ(result.err, note("notarized"));
}
