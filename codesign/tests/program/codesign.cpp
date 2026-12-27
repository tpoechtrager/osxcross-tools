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

// Signing, verifying, displaying and removing signatures with the codesign
// program. The messages are those of Apple's codesign.

#include <sys/stat.h>

#include "common/base/util/bytes.h"
#include "common/base/util/file.h"
#include "harness/bundles.h"
#include "harness/csverify.h"
#include "common/tests/harness/macho-fixtures.h"
#include "harness/program.h"
#include "harness/signatures.h"
#include "common/codesign/signature/slots.h"
#include "common/crypto/crypto.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

const std::string Entitlements =
    "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
    "<plist version=\"1.0\"><dict>"
    "<key>com.apple.security.get-task-allow</key><true/>"
    "<key>a</key><array><string>x &amp; y</string><integer>5</integer>"
    "</array></dict></plist>\n";

std::string readText(const std::string &path) {
  std::string content;
  REQUIRE(ut::readFile(path, content));
  return content;
}

} // unnamed namespace

TEST("sign, verify and display") {
  const std::string path = harness::copyMachO("arm64-exe", "tool");
  ut::RunResult result = harness::runCodesign({"-s", "-", path});
  CHECK_EQ(result.exitCode, 0);
  CHECK_EQ(result.err, "");
  CHECK(harness::checkSignature(path).isValid());

  struct stat st;
  REQUIRE(!stat(path.c_str(), &st));
  CHECK_EQ(st.st_mode & 0777, 0755u);

  result = harness::runCodesign({"-v", path});
  CHECK_EQ(result.exitCode, 0);
  CHECK_EQ(result.err, "");

  result = harness::runCodesign({"--verify", "--verbose", path});
  CHECK_EQ(result.err, path + ": valid on disk\n" + path +
                           ": satisfies its Designated Requirement\n");

  result = harness::runCodesign({"-d", path});
  CHECK_EQ(result.exitCode, 0);
  CHECK_CONTAINS(result.err, "Executable=");
  CHECK_CONTAINS(result.err, "/tool\n");

  result = harness::runCodesign({"-dvvvv", path});
  const harness::SignatureCheck check = harness::checkSignature(path);
  CHECK_CONTAINS(result.err, "Identifier=" + check.get("0.cd0.identifier") +
                                 "\nFormat=Mach-O thin (arm64)\n"
                                 "CodeDirectory v=20400 size=");
  CHECK_CONTAINS(result.err, "flags=0x2(adhoc) hashes=3+2 "
                             "location=embedded\n"
                             "VersionPlatform=1\nVersionMin=720896\n"
                             "VersionSDK=917504\nHash type=sha256 size=32\n");
  CHECK_CONTAINS(result.err, "\nCDHash=" + check.get("0.cd0.cdhash") + "\n");
  CHECK_CONTAINS(result.err, "Executable Segment flags=0x1\nPage size=16384\n");
  CHECK_CONTAINS(result.err, "Signature=adhoc\nInfo.plist=not bound\n"
                             "TeamIdentifier=not set\n"
                             "Sealed Resources=none\n"
                             "Internal requirements count=0 size=12\n");

  result = harness::runCodesign({"-d", "-r-", path});
  CHECK_EQ(result.out, "# designated => cdhash H\"" +
                           check.get("0.cd0.cdhash") + "\"\n");
}

TEST("display a signature with SHA-1 and SHA-256") {
  // Apple's codesign shows the SHA-256 CodeDirectory, lists the candidates
  // in the order of their hash types and computes the CMSDigest with
  // SHA-256 over the SHA-1 CodeDirectory. Its implicit designated
  // requirement has both CDHashes.
  const std::string path = harness::copyMachO("x86_64-versionmin", "tool");
  REQUIRE(harness::runCodesign({"-s", "-", path}).exitCode == 0);
  const harness::SignatureCheck check = harness::checkSignature(path);
  REQUIRE(check.get("0.cd0.hash_type") == "1");
  REQUIRE(check.get("0.cd1.hash_type") == "2");

  ut::RunResult result = harness::runCodesign({"-dvvvv", path});
  CHECK_CONTAINS(result.err, "CodeDirectory v=20400 size=" +
                                 check.get("0.cd1.length") +
                                 " flags=0x2(adhoc) hashes=6+2 "
                                 "location=embedded\n");
  CHECK_CONTAINS(result.err,
                 "Hash type=sha256 size=32\n"
                 "CandidateCDHash sha1=" + check.get("0.cd0.cdhash") +
                     "\nCandidateCDHashFull sha1=" +
                     check.get("0.cd0.cdhash_full") +
                     "\nCandidateCDHash sha256=" + check.get("0.cd1.cdhash") +
                     "\nCandidateCDHashFull sha256=" +
                     check.get("0.cd1.cdhash_full") +
                     "\nHash choices=sha1,sha256\nCMSDigest=" +
                     check.get("0.cd0.sha256") + "\nCMSDigestType=2\n");
  CHECK_CONTAINS(result.err, "\nCDHash=" + check.get("0.cd1.cdhash") + "\n");

  result = harness::runCodesign({"-d", "-r-", path});
  CHECK_EQ(result.out, "# designated => cdhash H\"" +
                           check.get("0.cd0.cdhash") + "\" or cdhash H\"" +
                           check.get("0.cd1.cdhash") + "\"\n");
  CHECK_EQ(harness::runCodesign({"-v", "-R=" + result.out.substr(15), path})
               .exitCode,
           0);
}

TEST("the platform of Apple's platform binaries") {
  // Apple's codesign on macOS 26 prints "Platform identifier=16" after the
  // CodeDirectory line of /bin/ls, whose CodeDirectories have the platform
  // byte 16. The fixture gets it after signing, so the signature is
  // invalid, but -d shows it.
  const std::string path = harness::copyMachO("arm64-exe", "tool");
  REQUIRE(harness::runCodesign({"-s", "-", path}).exitCode == 0);
  const harness::SignatureCheck check = harness::checkSignature(path);
  std::string data = readText(path);
  const size_t directory = data.find(std::string("\xfa\xde\x0c\x02", 4),
                                     std::stoul(check.get("0.dataoff")));
  REQUIRE(directory != std::string::npos);
  data[directory + 38] = 16;
  REQUIRE(ut::writeFile(path, data));

  const ut::RunResult result = harness::runCodesign({"-dv", path});
  CHECK_CONTAINS(result.err, "location=embedded\nPlatform identifier=16\n"
                             "Signature=adhoc\n");
}

TEST("display a signature with SHA-384 only") {
  const std::string path = harness::copyMachO("arm64-exe", "tool");
  REQUIRE(harness::runCodesign(
              {"-s", "-", "--digest-algorithm=sha384", path})
              .exitCode == 0);
  const harness::SignatureCheck check = harness::checkSignature(path);
  ut::RunResult result = harness::runCodesign({"-dvvv", path});
  CHECK_CONTAINS(result.err,
                 "Hash type=sha384 size=48\n"
                 "CandidateCDHash sha384=" + check.get("0.cd0.cdhash") +
                     "\nCandidateCDHashFull sha384=" +
                     check.get("0.cd0.cdhash_full") +
                     "\nHash choices=sha384\nCMSDigest=" +
                     check.get("0.cd0.sha256") + "\nCMSDigestType=2\n");
}

TEST("entitlements of libraries need --force-library-entitlements") {
  const std::string path = harness::copyMachO("arm64-dylib", "lib.dylib");
  REQUIRE(ut::writeFile(ut::tmpDir() + "/e.plist", Entitlements));
  ut::RunResult result = harness::runCodesign(
      {"-s", "-", "--entitlements", ut::tmpDir() + "/e.plist", path});
  CHECK_EQ(result.exitCode, 0);
  CHECK_EQ(harness::checkSignature(path).get("0.slots"), "0,2,65536");

  result = harness::runCodesign({"-f", "-s", "-", "--entitlements",
                                 ut::tmpDir() + "/e.plist",
                                 "--force-library-entitlements", path});
  CHECK_EQ(result.exitCode, 0);
  CHECK_EQ(harness::checkSignature(path).get("0.slots"), "0,2,5,7,65536");
}

TEST("an existing signature") {
  const std::string path = harness::copyMachO("x86_64-exe", "tool");
  REQUIRE(harness::runCodesign({"-s", "-", path}).exitCode == 0);

  ut::RunResult result = harness::runCodesign({"-s", "-", path});
  CHECK_EQ(result.exitCode, 1);
  CHECK_EQ(result.err, path + ": is already signed\n");

  result = harness::runCodesign({"-f", "-s", "-", "-i", "new.id", path});
  CHECK_EQ(result.exitCode, 0);
  CHECK_EQ(result.err, path + ": replacing existing signature\n");
  CHECK_EQ(harness::checkSignature(path).get("0.cd0.identifier"), "new.id");

  result = harness::runCodesign(
      {"-f", "-s", "-", "--preserve-metadata=identifier", path});
  CHECK_EQ(harness::checkSignature(path).get("0.cd0.identifier"), "new.id");
}

TEST("--digest-algorithm=sha1 alone is refused, SHA-1 is warned about") {
  // The messages of Apple's codesign on macOS 27.3.
  const std::string path = harness::copyMachO("arm64-exe");
  const std::string before = readText(path);
  ut::RunResult result = harness::runCodesign(
      {"-fs", "-", "--digest-algorithm=sha1", path, path});
  CHECK_EQ(result.exitCode, 1);
  CHECK_EQ(result.err,
           "error: signing with only SHA1 not allowed. Please remove `sha1` "
           "from the `--digest-algorithm` code signing flag.\n");
  CHECK(readText(path) == before);

  const std::string warning =
      "warning: signing with SHA1 will be deprecated soon. Please remove "
      "`sha1` from the `--digest-algorithm=sha1` code signing flag.\n";

  // Apple's codesign only refuses the exact argument "sha1".
  for (const char *list : {"sha1,sha1", "sha256,sha1"}) {
    result = harness::runCodesign(
        {"-fs", "-", "--digest-algorithm=" + std::string(list), path});
    CHECK_EQ(result.exitCode, 0);
    CHECK_CONTAINS(result.err, warning);
  }

  result = harness::runCodesign(
      {"-fs", "-", "--digest-algorithm=sha256", path});
  CHECK(result.err.find("SHA1") == std::string::npos);
  CHECK_EQ(harness::runCodesign({"-v", "--digest-algorithm=sha1", path})
               .exitCode,
           0);
}

TEST("-o linker-signed marks the signature as a linker's") {
  // As Apple's codesign on macOS 27.3: the flag is kept, and such a
  // signature is replaced without -f and nothing of it is preserved.
  const std::string script = ut::tmpDir() + "/script";
  REQUIRE(ut::writeFile(script, "#!/bin/sh\n"));
  std::vector<std::string> paths = {harness::copyMachO("arm64-exe"),
                                    harness::copyDiskImage("small.dmg")};

  // The signature of a script goes into extended attributes.
  if (util::replaceFile(script, util::toBytes("#!/bin/sh\n"),
                        {{"org.example.test", {1}}}))
    paths.push_back(script);

  for (const std::string &path : paths) {
    ut::Context context(path);
    REQUIRE(harness::runCodesign({"-f", "-s", "-", "-i", "old.name", "-o",
                                  "linker-signed", path})
                .exitCode == 0);
    CHECK_CONTAINS(harness::runCodesign({"-dv", path}).err,
                   "flags=0x20002(adhoc,linker-signed)");
    CHECK_EQ(harness::runCodesign({"-v", path}).exitCode, 0);
    CHECK_EQ(harness::runCodesign({"-s", "-", "--preserve-metadata=flags,"
                                               "identifier",
                                   path})
                 .exitCode,
             0);
    const std::string text = harness::runCodesign({"-dv", path}).err;
    CHECK_CONTAINS(text, "flags=0x2(adhoc)");
    CHECK(text.find("Identifier=old.name") == std::string::npos);
    CHECK_EQ(harness::runCodesign({"-s", "-", path}).exitCode, 1);
  }
}

TEST("CSFlags can ask for linker-signed") {
  const std::string app = harness::makeMacApp();
  REQUIRE(ut::writeFile(
      app + "/Contents/Info.plist",
      "<plist version=\"1.0\"><dict><key>CFBundleExecutable</key>"
      "<string>App</string><key>CSFlags</key>"
      "<string>linker-signed</string></dict></plist>\n"));
  REQUIRE(harness::runCodesign({"-f", "-s", "-", "--deep", app}).exitCode ==
          0);
  CHECK_CONTAINS(harness::runCodesign({"-dv", app}).err,
                 "flags=0x20002(adhoc,linker-signed)");
}

TEST("a guest requirement does not set the host flag") {
  // As Apple's codesign on macOS 27.3, although its man page says so.
  const std::string path = harness::copyMachO("arm64-exe");
  REQUIRE(harness::runCodesign({"-fs", "-", "-r=guest => identifier x", path})
              .exitCode == 0);
  CHECK_CONTAINS(harness::runCodesign({"-d", "-r-", path}).out,
                 "guest => identifier x\n");
  CHECK_CONTAINS(harness::runCodesign({"-dv", path}).err,
                 "flags=0x2(adhoc) ");
}

TEST("--preserve-metadata=runtime keeps the hardened runtime") {
  const std::string path = harness::copyMachO("arm64-exe", "tool");
  REQUIRE(harness::runCodesign({"-s", "-", "-o", "runtime,kill",
                                "--runtime-version", "11.0", path})
              .exitCode == 0);
  const auto flags = [&]() {
    const std::string err = harness::runCodesign({"-dvvv", path}).err;
    const size_t at = err.find("flags=");
    REQUIRE(at != std::string::npos);
    return err.substr(at, err.find(' ', at) - at) +
           (err.find("Runtime Version=11.0.0") != std::string::npos ? " 11"
                                                                    : "");
  };
  const auto resign = [&](std::vector<std::string> more) {
    std::vector<std::string> args = {"-f", "-s", "-"};
    args.insert(args.end(), more.begin(), more.end());
    args.push_back(path);
    REQUIRE(harness::runCodesign(args).exitCode == 0);
  };

  // What codesign on macOS 26 gives: only the runtime flag, with the old
  // version, also with --runtime-version.
  resign({"--preserve-metadata=identifier,entitlements,runtime",
          "--runtime-version", "12.0"});
  CHECK_EQ(flags(), "flags=0x10002(adhoc,runtime) 11");

  // The other parts do not keep it.
  for (const char *part : {"identifier", "requirements", "entitlements",
                           "launch-constraints", "library-constraints"}) {
    ut::Context context(part);
    resign({"-o", "runtime"});
    resign({"--preserve-metadata=" + std::string(part)});
    CHECK_EQ(flags(), "flags=0x2(adhoc)");
  }

  // -o replaces the flags.
  resign({"-o", "runtime", "--runtime-version", "11.0"});
  resign({"--preserve-metadata=runtime,flags", "-o", "kill"});
  CHECK_EQ(flags(), "flags=0x202(adhoc,kill)");
}

TEST("entitlements in and out") {
  const std::string path = harness::copyMachO("arm64-exe", "tool");
  REQUIRE(ut::writeFile(ut::tmpDir() + "/e.plist", Entitlements));
  ut::RunResult result = harness::runCodesign(
      {"-s", "-", "--entitlements", ut::tmpDir() + "/e.plist", path});
  CHECK_EQ(result.exitCode, 0);
  const harness::SignatureCheck check = harness::checkSignature(path);
  CHECK(check.isValid());
  CHECK_EQ(check.get("0.slots"), "0,2,5,7,65536");

  result = harness::runCodesign({"-d", "--entitlements", "-", path});
  CHECK_EQ(result.out, "[Dict]\n"
                       "\t[Key] a\n"
                       "\t[Value]\n"
                       "\t\t[Array]\n"
                       "\t\t\t[String] x & y\n"
                       "\t\t\t[Int] 5\n"
                       "\t[Key] com.apple.security.get-task-allow\n"
                       "\t[Value]\n"
                       "\t\t[Bool] true\n");

  result = harness::runCodesign({"-d", "--entitlements", "-", "--xml", path});
  CHECK_EQ(result.out,
           "<?xml version=\"1.0\" encoding=\"UTF-8\"?><!DOCTYPE plist PUBLIC "
           "\"-//Apple//DTD PLIST 1.0//EN\" "
           "\"https://www.apple.com/DTDs/PropertyList-1.0.dtd\"><plist "
           "version=\"1.0\"><dict><key>a</key><array><string>x &amp; y"
           "</string><integer>5</integer></array><key>com.apple.security."
           "get-task-allow</key><true/></dict></plist>\n");

  result = harness::runCodesign(
      {"-d", "--entitlements", ut::tmpDir() + "/out.der", "--der", path});
  CHECK_EQ(result.exitCode, 0);
  // The DER of slot 7, which csverify.py compared with its own encoding.
  const std::string der = readText(ut::tmpDir() + "/out.der");
  REQUIRE(der.size() > 2);
  CHECK_EQ(der[0], '\x70');
  CHECK_EQ(static_cast<size_t>(der[1]) + 2, der.size());

  REQUIRE(ut::writeFile(ut::tmpDir() + "/bad.plist", "<plist><dict>"));
  result = harness::runCodesign({"-f", "-s", "-", "--entitlements",
                                 ut::tmpDir() + "/bad.plist", path});
  CHECK_EQ(result.exitCode, 1);
  CHECK_CONTAINS(result.err, "Failed to parse entitlements");
}

TEST("preserved entitlements get the DER slot") {
  const std::string path = harness::copyMachO("arm64-exe", "tool");
  REQUIRE(ut::writeFile(ut::tmpDir() + "/e.plist", Entitlements));
  REQUIRE(harness::runCodesign({"-s", "-", "--entitlements",
                                ut::tmpDir() + "/e.plist", path})
              .exitCode == 0);

  // A signature as older tools wrote it, with the XML slot only.
  std::vector<blob::Entry> blobs = harness::readBlobs(path);

  for (size_t i = 0; i < blobs.size(); ++i) {
    if (blobs[i].type == signature::SlotDEREntitlements) {
      blobs.erase(blobs.begin() + static_cast<ptrdiff_t>(i));
      break;
    }
  }

  harness::writeBlobs(path, blobs);
  REQUIRE(harness::runCodesign(
              {"-f", "-s", "-", "--preserve-metadata=entitlements", path})
              .exitCode == 0);
  const harness::SignatureCheck check = harness::checkSignature(path);
  CHECK(check.isValid());
  CHECK_EQ(check.get("0.slots"), "0,2,5,7,65536");
}

TEST("--der converts the entitlements of a signature without DER") {
  const std::string path = harness::copyMachO("arm64-exe", "tool");
  REQUIRE(ut::writeFile(ut::tmpDir() + "/e.plist", Entitlements));
  REQUIRE(harness::runCodesign({"-s", "-", "--entitlements",
                                ut::tmpDir() + "/e.plist", path})
              .exitCode == 0);
  const std::vector<std::string> args = {"-d", "--entitlements", "-", "--der",
                                         path};
  const std::string der = harness::runCodesign(args).out;
  std::vector<blob::Entry> blobs = harness::readBlobs(path);

  for (size_t i = 0; i < blobs.size(); ++i) {
    if (blobs[i].type == signature::SlotDEREntitlements) {
      blobs.erase(blobs.begin() + static_cast<ptrdiff_t>(i));
      break;
    }
  }

  harness::writeBlobs(path, blobs);
  CHECK_EQ(harness::runCodesign(args).out, der);
  CHECK_EQ(harness::runCodesign({"-d", "--entitlements", "-", "--xml",
                                 "--der", path})
               .out,
           der);
}

// Apple's codesign on macOS 27 refuses such XML only in a file.
TEST("preserved entitlements may have XML that a file may not have") {
  const std::string path = harness::copyMachO("arm64-exe", "tool");
  REQUIRE(ut::writeFile(ut::tmpDir() + "/e.plist", Entitlements));
  REQUIRE(harness::runCodesign({"-s", "-", "--entitlements",
                                ut::tmpDir() + "/e.plist", path})
              .exitCode == 0);
  std::vector<blob::Entry> blobs = harness::readBlobs(path);
  std::string xml, der;

  for (blob::Entry &entry : blobs) {
    if (entry.type == signature::SlotEntitlements) {
      xml = util::toString(entry.payload);
      const size_t line = xml.find("\n<plist");
      REQUIRE(line != std::string::npos);
      xml[line] = '\r';
      entry.payload = util::toBytes(xml);
    } else if (entry.type == signature::SlotDEREntitlements) {
      der = util::toString(entry.payload);
    }
  }

  harness::writeBlobs(path, blobs);
  const ut::RunResult result = harness::runCodesign(
      {"-f", "-s", "-", "--preserve-metadata=entitlements", path});
  CHECK_EQ(result.exitCode, 0);
  CHECK(harness::checkSignature(path).isValid());

  for (const blob::Entry &entry : harness::readBlobs(path)) {
    if (entry.type == signature::SlotEntitlements)
      CHECK(util::toString(entry.payload) == xml);
    else if (entry.type == signature::SlotDEREntitlements)
      CHECK(util::toString(entry.payload) == der);
  }
}

TEST("verification finds changes") {
  const std::string path = harness::copyMachO("universal", "fat");
  REQUIRE(harness::runCodesign({"-s", "-", path}).exitCode == 0);
  std::string data = readText(path);
  // A byte in the second architecture, arm64.
  const util::Bytes header = util::toBytes(data.substr(0, 48));
  data[util::readBE32(header.data() + 8 + 20 + 8) + 0x2000] ^= 1;
  REQUIRE(ut::writeFile(path, data));

  ut::RunResult result = harness::runCodesign({"-vvvv", path});
  CHECK_EQ(result.exitCode, 1);
  CHECK_EQ(result.err, path + ": invalid signature (code or signature have "
                              "been modified)\nIn architecture: arm64\n");

  result = harness::runCodesign({"-v", "-a", "x86_64", path});
  CHECK_EQ(result.exitCode, 0);
}

TEST("files that are not signed or not Mach-O") {
  const std::string path = harness::copyMachO("arm64-exe", "tool");
  ut::RunResult result = harness::runCodesign({"-v", path});
  CHECK_EQ(result.exitCode, 1);
  CHECK_EQ(result.err, path + ": code object is not signed at all\n"
                               "In architecture: arm64\n");

  result = harness::runCodesign({"-d", path});
  CHECK_EQ(result.err, path + ": code object is not signed at all\n");

  // Apple's codesign on macOS 26 names no architecture for object files,
  // such as crt1.o of the macOS SDK in Xcode 27.3.
  const std::string object = harness::copyMachO("arm64-object", "object.o");
  result = harness::runCodesign({"-v", object});
  CHECK_EQ(result.exitCode, 1);
  CHECK_EQ(result.err, object + ": code object is not signed at all\n");

  result = harness::runCodesign({"-v", ut::tmpDir() + "/missing"});
  CHECK_EQ(result.err, ut::tmpDir() + "/missing: No such file or directory\n");
}

TEST("a file that is not code is not signed") {
  // As Apple's codesign on macOS 26 reports each of these files.
  const std::string path = ut::tmpDir() + "/file";
  const std::string contents[] = {
      "",
      "#!/bin/sh\n",
      std::string(3000, '\0'),
      "!<arch>\n",
      std::string("\xcf\xfa\xed\xfe", 4),
      std::string("\xca\xfe\xba\xbe\0\0\0\x37", 8) + "a Java class",
  };
  const std::vector<std::string> commands[] = {
      {"-v"},
      {"-v", "--deep", "--strict"},
      {"-v", "-a", "arm64"},
      {"-d"},
      {"-d", "-r-"},
      {"-d", "--entitlements", "-"},
      {"-d", "--all-architectures"},
  };

  for (const std::string &content : contents) {
    REQUIRE(ut::writeFile(path, content));

    for (std::vector<std::string> command : commands) {
      command.push_back(path);
      const ut::RunResult result = harness::runCodesign(command);
      CHECK_EQ(result.exitCode, 1);
      CHECK_EQ(result.out, "");
      CHECK_EQ(result.err, path + ": code object is not signed at all\n");
    }
  }
}

TEST("remove the signature, dry runs and the file list") {
  const std::string path = harness::copyMachO("arm64-exe", "tool");
  const std::string original = readText(path);

  ut::RunResult result = harness::runCodesign({"-s", "-", "--dryrun", path});
  CHECK_EQ(result.exitCode, 0);
  CHECK(readText(path) == original);

  result = harness::runCodesign(
      {"-s", "-", "--file-list", ut::tmpDir() + "/list", path});
  CHECK_EQ(readText(ut::tmpDir() + "/list"), path + "\n");

  result = harness::runCodesign({"--remove-signature", path});
  CHECK_EQ(result.exitCode, 0);
  CHECK_EQ(readText(path).size(), original.size());
  result = harness::runCodesign({"-v", path});
  CHECK_EQ(result.err, path + ": code object is not signed at all\n"
                               "In architecture: arm64\n");
}

TEST("several files, with and without --continue") {
  const std::string a = harness::copyMachO("arm64-exe", "a");
  const std::string b = harness::copyMachO("arm64-exe", "b");
  const std::string c = harness::copyMachO("x86_64-exe", "c");
  std::string core = readText(b);
  core[12] = 4; // MH_CORE
  REQUIRE(ut::writeFile(b, core));

  ut::RunResult result = harness::runCodesign({"-s", "-", a, b, c});
  CHECK_EQ(result.exitCode, 1);
  CHECK_EQ(result.err, b + ": only executables, libraries and bundles can be "
                           "signed\n");
  CHECK_EQ(harness::runCodesign({"-v", c}).exitCode, 1);

  result = harness::runCodesign({"-f", "-s", "-", "--continue", a, b, c});
  CHECK_EQ(result.exitCode, 1);
  CHECK_EQ(harness::runCodesign({"-v", c}).exitCode, 0);
}

TEST("verification goes on after a requirement that is not satisfied") {
  const std::string good = harness::copyMachO("arm64-exe", "good");
  const std::string other = harness::copyMachO("x86_64-exe", "other");
  const std::string unsignedFile = harness::copyMachO("arm64-exe", "plain");
  REQUIRE(harness::runCodesign({"-s", "-", good, other}).exitCode == 0);
  const std::string failed = "test-requirement: code failed to satisfy "
                             "specified code requirement(s)\n";
  const std::string missing = unsignedFile + ": code object is not signed at "
                                             "all\nIn architecture: arm64\n";
  const std::string rule = "-R=identifier nope";

  // Measured with Apple's codesign of macOS 27.
  ut::RunResult result = harness::runCodesign({"-v", rule, good, other});
  CHECK_EQ(result.exitCode, 3);
  CHECK_EQ(result.err, failed + failed);

  result = harness::runCodesign({"-v", rule, good, unsignedFile, other});
  CHECK_EQ(result.exitCode, 1);
  CHECK_EQ(result.err, failed + missing);

  result = harness::runCodesign({"-v", rule, unsignedFile, good});
  CHECK_EQ(result.exitCode, 1);
  CHECK_EQ(result.err, missing);

  result = harness::runCodesign(
      {"-v", "--continue", rule, good, unsignedFile});
  CHECK_EQ(result.exitCode, 3);
  CHECK_EQ(result.err, failed + missing);

  result = harness::runCodesign(
      {"-v", "--continue", rule, unsignedFile, good});
  CHECK_EQ(result.exitCode, 1);
  CHECK_EQ(result.err, missing + failed);
}

TEST("every architecture is displayed with --all-architectures") {
  const std::string path = harness::copyMachO("universal3", "fat");
  REQUIRE(harness::runCodesign({"-s", "-", path}).exitCode == 0);
  ut::RunResult result =
      harness::runCodesign({"-d", "-v", "--all-architectures", path});
  // Apple's codesign sorts by the CPU subtype as a signed number: arm64e
  // (0x80000002) before arm64 (0).
  CHECK_EQ(ut::countOf(result.err, "Format=Mach-O universal (x86_64 arm64e "
                                   "arm64)\n"),
           3u);
  CHECK_EQ(ut::countOf(result.err, "Page size"), 0u);

  result = harness::runCodesign({"-d", "-vvvv", "-a", "arm64e", path});
  CHECK_CONTAINS(result.err, "Page size=16384");
  result = harness::runCodesign({"-d", "-r-", path});
  CHECK_EQ(ut::countOf(result.out, " or cdhash H\""), 2u);
}

// With an OPENSSL_CONF that loads only the null provider, OpenSSL cannot
// hash. codesign aborted with std::bad_alloc there.
TEST("a failure of OpenSSL names the builtin backend") {
  const crypto::Backend *openssl = crypto::findBackend("openssl");

  if (!openssl || openssl->getLibraryVersion().compare(0, 8, "OpenSSL "))
    SKIP("needs the OpenSSL backend with OpenSSL 3");

  const std::string config = ut::tmpDir() + "/null.cnf";
  REQUIRE(ut::writeFile(config, "openssl_conf = openssl_init\n"
                                "[openssl_init]\n"
                                "providers = provider_sect\n"
                                "[provider_sect]\n"
                                "null = null_sect\n"
                                "[null_sect]\n"
                                "activate = 1\n"));
  const std::string path = harness::copyMachO("arm64-exe", "tool");
  ut::RunResult result = harness::runCodesign(
      {"-s", "-", path},
      {"OPENSSL_CONF=" + config, "OSXCROSS_TOOLS_CRYPTO=openssl"});
  CHECK_EQ(result.exitCode, 1);
  CHECK_CONTAINS(result.err, "codesign: OpenSSL cannot compute the hash: ");

  if (!crypto::findBackend("builtin")) {
    CHECK_NOT_CONTAINS(result.err, "note:");
    return;
  }

  CHECK_CONTAINS(result.err,
                 "codesign: note: this error comes from OpenSSL; set "
                 "OSXCROSS_TOOLS_CRYPTO=builtin to use the builtin crypto "
                 "code instead\n");
  result = harness::runCodesign(
      {"-s", "-", path},
      {"OPENSSL_CONF=" + config, "OSXCROSS_TOOLS_CRYPTO=builtin"});
  CHECK_EQ(result.exitCode, 0);
}

TEST("file-list reports successful targets only and supports stdout") {
  const std::string path = harness::copyMachO("arm64-exe", "tool");
  REQUIRE(harness::runCodesign({"-s", "-", path}).exitCode == 0);
  const auto result = harness::runCodesign(
      {"-d", "--continue", "--file-list", "-", path + ".missing", path});
  CHECK_EQ(result.exitCode, 1);
  CHECK_EQ(result.out, path + "\n");
  CHECK_EQ(harness::runCodesign(
               {"-fs", "-", "--dryrun", "--file-list", "-", path}).out,
           path + "\n");
}

// As Apple's codesign on macOS 26.
TEST("no library validation for i386") {
  const std::string path = harness::copyMachO("i386-exe");
  const ut::RunResult result =
      harness::runCodesign({"-s", "-", "-o", "library", path});
  CHECK_EQ(result.exitCode, 1);
  CHECK_CONTAINS(result.err,
                 "library validation flag cannot be used with an i386 binary");
}

TEST("-a takes the numbers of a CPU type and subtype") {
  const std::string path = harness::copyMachO("universal3", "fat");
  REQUIRE(harness::runCodesign({"-s", "-", path}).exitCode == 0);

  struct Case {
    const char *argument;
    const char *architecture;
  };

  // universal3 has x86_64, arm64e and arm64. The choice is that of Apple's
  // codesign of macOS 27.
  const Case cases[] = {
      {"16777228", "arm64"},    {"0x0100000c", "arm64"},
      {"16777228,0", "arm64"},  {"16777228,2", "arm64e"},
      {"16777228,99", "arm64"}, {"16777228,", "arm64"},
      {"16777228,0x80000002", "arm64"}, {"16777223", "x86_64"},
      {"arm64e", "arm64e"},
  };

  for (const Case &c : cases) {
    ut::Context context(c.argument);
    ut::RunResult result =
        harness::runCodesign({"-d", "-v", "-a", c.argument, path});
    CHECK_EQ(result.exitCode, 0);
    CHECK_CONTAINS(result.err, std::string("Format=Mach-O thin (") +
                                   c.architecture + ")\n");
    CHECK_EQ(harness::runCodesign({"-v", "-a", c.argument, path}).exitCode,
             0);
  }

  ut::RunResult result = harness::runCodesign({"-d", "-v", "-a", "0", path});
  CHECK_CONTAINS(result.err, "Format=Mach-O universal (");

  for (const char *option : {"-v", "-d"}) {
    ut::Context context(option);

    for (const char *missing : {"7", "12", "99"}) {
      result = harness::runCodesign({option, "-a", missing, path});
      CHECK_EQ(result.exitCode, 1);
      CHECK_EQ(result.err, path + ": object file format unrecognized, "
                                  "invalid, or unsuitable\n");
    }
  }
}

TEST("--preserve-metadata takes abbreviated names") {
  const std::string path = harness::copyMachO("arm64-exe", "tool");

  // The identifier and flags after signing again, with 'list' for the
  // value, or without a value for nullptr.
  const auto resign = [&path](const char *list) {
    REQUIRE(harness::runCodesign(
                {"-fs", "-", "-i", "org.example.kept", "-o", "runtime", path})
                .exitCode == 0);
    std::string option = "--preserve-metadata";

    if (list)
      option += std::string("=") + list;

    REQUIRE(harness::runCodesign({"-fs", "-", option, path}).exitCode == 0);
    const std::string text =
        harness::runCodesign({"-d", "-v", path}).err;
    return std::string(ut::countOf(text, "Identifier=org.example.kept\n")
                           ? "identifier "
                           : "") +
           (ut::countOf(text, "(adhoc,runtime)") ? "runtime" : "");
  };

  struct Case {
    const char *list;
    const char *kept;
  };

  // Measured with Apple's codesign of macOS 27.
  const Case cases[] = {
      {"i", "identifier "},     {"ident", "identifier "},
      {"e", ""},                {"f", "runtime"},
      {"r", ""},                {"res", ""},
      {"ru", "runtime"},        {"run", "runtime"},
      {"identi,fl", "identifier runtime"},
      {"", "identifier "},
  };

  for (const Case &c : cases) {
    ut::Context context(c.list);
    CHECK_EQ(resign(c.list), c.kept);
  }

  CHECK_EQ(resign(nullptr), "identifier runtime");

  for (const char *list : {"language", "lang", "identifiers", "i,x"}) {
    ut::Context context(list);
    CHECK_EQ(harness::runCodesign(
                 {"-fs", "-", std::string("--preserve-metadata=") + list,
                  path})
                 .exitCode,
             2);
  }
}

TEST("-dvv counts the signatures of a signature with a CMS slot") {
  const std::string path = harness::copyMachO("arm64-exe", "tool");
  REQUIRE(harness::runCodesign({"-s", "-", path}).exitCode == 0);
  const std::string counts = "Total signatures=1\nChosen signature=1\n";

  CHECK_CONTAINS(harness::runCodesign({"-dvv", path}).err, counts);
  CHECK_NOT_CONTAINS(harness::runCodesign({"-dv", path}).err, "signatures");

  // A linker signature has no slot for a CMS signature.
  const std::string linked = harness::copyMachO("arm64-exe", "linked");
  CHECK_NOT_CONTAINS(harness::runCodesign({"-dvvvv", linked}).err,
                     "signatures");
}
