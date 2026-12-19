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

// The codesign program with big-endian PowerPC files: thin files, universal
// files with PowerPC and x86 slices in both orders, apps and detached
// signatures. The files are synthetic (tests/scripts/gen-fixtures.py).

#include "common/base/util/bytes.h"
#include "harness/bundles.h"
#include "harness/csverify.h"
#include "common/tests/harness/macho-fixtures.h"
#include "harness/program.h"
#include "common/base/macho/macho.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

std::string readText(const std::string &path) {
  std::string content;
  REQUIRE(ut::readFile(path, content));
  return content;
}

// The file offset of the slice with this index in a universal file with
// fat_arch entries.
uint64_t sliceOffset(const std::string &data, size_t index, bool fat64) {
  const util::Bytes bytes = util::toBytes(data);
  const uint8_t *entry = bytes.data() + 8 + index * (fat64 ? 32 : 20);
  return fat64 ? util::readBE64(entry + 8) : util::readBE32(entry + 8);
}

} // unnamed namespace

TEST("PowerPC files are signed, signed again, verified and unsigned") {
  const char *names[] = {"ppc-exe",         "ppc970-exe",  "ppc64-exe",
                         "ppc-dylib",       "ppc64-dylib", "ppc-bundle",
                         "ppc-noversion",   "ppc64-noversion"};

  for (const char *name : names) {
    ut::Context context(name);
    const std::string arch = harness::machoInfo(name, "arch");
    const std::string path = harness::copyMachO(name, "tool");
    const std::string original = readText(path);

    ut::RunResult result = harness::runCodesign({"-s", "-", path});
    CHECK_EQ(result.exitCode, 0);
    CHECK_EQ(result.err, "");
    CHECK(harness::checkSignature(path).isValid());
    CHECK_EQ(harness::runCodesign({"-v", path}).exitCode, 0);
    CHECK_EQ(harness::runCodesign({"-v", "-a", arch, path}).exitCode, 0);

    result = harness::runCodesign({"-v", "-a", "x86_64", path});
    CHECK_EQ(result.exitCode, 1);

    result = harness::runCodesign({"-dvvvv", path});
    CHECK_CONTAINS(result.err, "Format=Mach-O thin (" + arch + ")\n");

    if (std::string(name).find("noversion") == std::string::npos)
      CHECK_CONTAINS(result.err, "Executable Segment flags=");
    else
      CHECK_NOT_CONTAINS(result.err, "Executable Segment");

    CHECK_CONTAINS(result.err, "Page size=4096\n");

    result = harness::runCodesign({"-s", "-", path});
    CHECK_EQ(result.exitCode, 1);
    CHECK_CONTAINS(result.err, path + ": is already signed");

    const std::string signedOnce = readText(path);
    result = harness::runCodesign({"-f", "-s", "-", path});
    CHECK_EQ(result.exitCode, 0);
    CHECK(harness::checkSignature(path).isValid());
    CHECK_EQ(harness::runCodesign({"-v", path}).exitCode, 0);
    // The signature is the same for the same input.
    CHECK(readText(path) == signedOnce);

    result = harness::runCodesign({"--remove-signature", path});
    CHECK_EQ(result.exitCode, 0);
    CHECK_EQ(readText(path).size(),
             util::alignUp(original.size(), 16));
    result = harness::runCodesign({"-v", path});
    CHECK_EQ(result.exitCode, 1);
    CHECK_EQ(result.err, path + ": code object is not signed at all\n"
                                "In architecture: " + arch + "\n");
  }
}

TEST("PowerPC files without a version command are signed like Apple's") {
  // Measured with Apple's codesign on macOS 26.0: SHA-1 and SHA-256 for the
  // Mac OS X 10.4 files and for files without a version command, which also
  // get CodeDirectory version 0x20100 and no executable segment.
  std::string path = harness::copyMachO("ppc-exe", "old");
  REQUIRE(harness::runCodesign({"-s", "-", path}).exitCode == 0);
  harness::SignatureCheck check = harness::checkSignature(path);
  CHECK_EQ(check.get("0.cd0.hash_type"), "1");
  CHECK_EQ(check.get("0.cd1.hash_type"), "2");
  CHECK_CONTAINS(harness::runCodesign({"-dvvvv", path}).err,
                 "VersionPlatform=1\nVersionMin=" +
                     std::to_string(0x000a0400) + "\nVersionSDK=" +
                     std::to_string(0x000a040b) + "\n");

  path = harness::copyMachO("ppc64-noversion", "plain");
  REQUIRE(harness::runCodesign({"-s", "-", path}).exitCode == 0);
  check = harness::checkSignature(path);
  CHECK_EQ(check.get("0.cd0.hash_type"), "1");
  CHECK_EQ(check.get("0.cd1.hash_type"), "2");
  CHECK_EQ(check.get("0.cd1.version"), "131328");
  const std::string shown = harness::runCodesign({"-dvvvv", path}).err;
  CHECK_CONTAINS(shown, "CodeDirectory v=20100 size=");
  CHECK_CONTAINS(shown, " flags=0x2(adhoc) hashes=6+2 location=embedded\n");
  CHECK_CONTAINS(shown, "Hash choices=sha1,sha256\n");
  CHECK_CONTAINS(shown, "Page size=4096\n");
}

TEST("a signed PowerPC slice is hashed over its big-endian bytes") {
  // The signature must not change what follows the load commands, and the
  // header is hashed as it is in the file.
  const std::string path = harness::copyMachO("ppc64-dylib", "lib");
  const std::string original = readText(path);
  REQUIRE(harness::runCodesign({"-s", "-", path}).exitCode == 0);
  const std::string signedFile = readText(path);
  const uint64_t commandsEnd =
      harness::machoNumber("ppc64-dylib", "commands_end");
  // Everything between the new command and __LINKEDIT is as before.
  CHECK(signedFile.compare(commandsEnd + 16,
                           harness::machoNumber("ppc64-dylib",
                                                "linkedit_offset") -
                               commandsEnd - 16,
                           original, commandsEnd + 16,
                           harness::machoNumber("ppc64-dylib",
                                                "linkedit_offset") -
                               commandsEnd - 16) == 0);
  CHECK_EQ(harness::runCodesign({"-v", path}).exitCode, 0);

  // A changed byte of the header changes the result.
  std::string changed = signedFile;
  changed[0x60] ^= 1;
  REQUIRE(ut::writeFile(path, changed));
  CHECK_EQ(harness::runCodesign({"-v", path}).exitCode, 1);
}

TEST("each architecture of a PowerPC universal file is selected") {
  struct Case {
    const char *name;
    bool fat64;
    const char *format;
    std::vector<std::string> archs; // in the order of the file
  };

  const Case cases[] = {
      {"universal-ppc", false, "Mach-O universal (i386 ppc)",
       {"ppc", "i386"}},
      {"universal-i386-ppc", false, "Mach-O universal (i386 ppc)",
       {"i386", "ppc"}},
      {"universal-ppc-ppc64", false,
       "Mach-O universal (i386 ppc x86_64 ppc64)",
       {"ppc", "ppc64", "i386", "x86_64"}},
      {"universal64-ppc64", true, "Mach-O universal (x86_64 ppc64)",
       {"ppc64", "x86_64"}},
  };

  for (const Case &c : cases) {
    ut::Context context(c.name);
    const std::string path = harness::copyMachO(c.name, "fat");
    ut::RunResult result = harness::runCodesign({"-s", "-", path});
    REQUIRE(result.exitCode == 0);
    CHECK_EQ(result.err, "");
    const harness::SignatureCheck check = harness::checkSignature(path);
    CHECK(check.isValid());

    result = harness::runCodesign({"-v", path});
    CHECK_EQ(result.exitCode, 0);
    result = harness::runCodesign({"-d", "-v", path});
    CHECK_CONTAINS(result.err, std::string("Format=") + c.format + "\n");

    for (const std::string &arch : c.archs) {
      ut::Context archContext("-a " + arch);
      CHECK_EQ(harness::runCodesign({"-v", "-a", arch, path}).exitCode, 0);
      result = harness::runCodesign({"-d", "-vvvv", "-a", arch, path});
      CHECK_EQ(result.exitCode, 0);
      CHECK_CONTAINS(result.err, "Page size=4096\n");
    }

    CHECK_EQ(harness::runCodesign({"-v", "-a", "arm64", path}).exitCode, 1);

    // Signing again keeps every slice valid; the files of the universal
    // file are written again at multiples of 16 KiB.
    REQUIRE(harness::runCodesign({"-f", "-s", "-", path}).exitCode == 0);
    CHECK(harness::checkSignature(path).isValid());
    CHECK_EQ(harness::runCodesign({"-v", path}).exitCode, 0);

    REQUIRE(harness::runCodesign({"--remove-signature", path}).exitCode ==
            0);
    result = harness::runCodesign({"-v", path});
    CHECK_EQ(result.exitCode, 1);
    CHECK_CONTAINS(result.err, "code object is not signed at all\n");
  }
}

TEST("a changed PowerPC slice fails the verification of all architectures") {
  const std::string path = harness::copyMachO("universal-ppc-ppc64", "fat");
  REQUIRE(harness::runCodesign({"-s", "-", path}).exitCode == 0);
  std::string data = readText(path);
  // The second slice of the file, ppc64.
  data[sliceOffset(data, 1, false) + 0x2000] ^= 1;
  REQUIRE(ut::writeFile(path, data));

  ut::RunResult result = harness::runCodesign({"-vvvv", path});
  CHECK_EQ(result.exitCode, 1);
  CHECK_EQ(result.err, path + ": invalid signature (code or signature have "
                              "been modified)\nIn architecture: ppc64\n");
  result = harness::runCodesign({"-v", "-a", "ppc64", path});
  CHECK_EQ(result.exitCode, 1);

  for (const char *arch : {"ppc", "i386", "x86_64"}) {
    ut::Context context(arch);
    CHECK_EQ(harness::runCodesign({"-v", "-a", arch, path}).exitCode, 0);
  }

  // The independent checker finds the page, and only in that slice.
  const harness::SignatureCheck check = harness::checkSignature(path);
  CHECK(!check.isValid());
  CHECK_CONTAINS(check.errors, "1.error=");
  CHECK_EQ(check.errors.find("0.error="), std::string::npos);
  CHECK_EQ(check.errors.find("2.error="), std::string::npos);
  CHECK_EQ(check.errors.find("3.error="), std::string::npos);
}

TEST("a PowerPC app is signed by directory and by main executable") {
  const std::string app = harness::makePowerPCApp();
  ut::RunResult result =
      harness::runCodesign({"-s", "-", "--deep", "-v", app});
  CHECK_EQ(result.exitCode, 0);
  CHECK_CONTAINS(result.err, app + ": signed bundle with Mach-O universal "
                                   "(i386 ppc) [com.example.ppc]\n");
  CHECK_EQ(harness::runCodesign({"-v", "--deep", "--strict", app}).exitCode,
           0);

  const std::string contents = app + "/Contents";
  // The helper is no bundle; the other files are checked with the bundles
  // that seal them.
  CHECK(harness::checkSignature(contents + "/MacOS/helper").isValid());
  CHECK_EQ(harness::runCodesign({"-v", contents + "/MacOS/helper"}).exitCode,
           0);
  const harness::BundleCheck bundle = harness::checkBundle(
      contents, contents + "/MacOS/Ppc", contents + "/Info.plist");
  CHECK_EQ(bundle.errors, "");
  CHECK_EQ(harness::runCodesign({"-v", contents + "/Frameworks/Lib.framework"})
               .exitCode,
           0);
  CHECK_EQ(harness::runCodesign({"-v", contents + "/PlugIns/Plugin.bundle"})
               .exitCode,
           0);
  CHECK_CONTAINS(harness::runCodesign({"-dvvvv", "-a", "ppc", app}).err,
                 "Page size=4096\n");

  CHECK_CONTAINS(
      harness::runCodesign({"-dv", contents + "/Frameworks/Lib.framework"}).err,
      "Format=bundle with Mach-O thin (ppc)\n");
  CHECK_CONTAINS(
      harness::runCodesign({"-dv", contents + "/MacOS/helper"}).err,
      "Format=Mach-O thin (ppc64)\n");

  // Changing a resource breaks the app, signing the main executable again
  // seals it.
  REQUIRE(ut::writeFile(contents + "/Resources/a.txt", "changed"));
  CHECK_EQ(harness::runCodesign({"-v", "--deep", app}).exitCode, 1);
  result = harness::runCodesign({"-fs", "-", contents + "/MacOS/Ppc"});
  CHECK_EQ(result.exitCode, 0);
  CHECK_EQ(harness::runCodesign({"-v", "--deep", app}).exitCode, 0);

  // A PowerPC executable in a nested bundle that changes after signing.
  const std::string plugin =
      contents + "/PlugIns/Plugin.bundle/Contents/MacOS/Plugin";
  std::string data = readText(plugin);
  data[0x1000] ^= 1;
  REQUIRE(ut::writeFile(plugin, data));
  CHECK_EQ(harness::runCodesign({"-v", "--deep", app}).exitCode, 1);
}

namespace {

// A universal file of two archives, the first for PowerPC (cputype 18) and
// the second for PowerPC 64-bit.
std::string fatArchive() {
  util::Bytes data;
  util::appendBE32(data, macho::MagicFat);
  util::appendBE32(data, 2);
  const uint32_t cpus[2][2] = {{macho::CPUTypePPC, 0},
                               {macho::CPUTypePPC64, 0}};

  for (int i = 0; i < 2; ++i) {
    util::appendBE32(data, cpus[i][0]);
    util::appendBE32(data, cpus[i][1]);
    util::appendBE32(data, 0x4000 * (i + 1));
    util::appendBE32(data, 8 + 100);
    util::appendBE32(data, 14);
  }

  for (int i = 0; i < 2; ++i) {
    data.resize(0x4000 * (i + 1), 0);
    util::append(data, std::string("!<arch>\n") + std::string(100, 'x'));
  }

  return util::toString(data);
}

} // unnamed namespace

TEST("a bundle without a main executable and one with a static archive") {
  // A directory of resources only.
  const std::string resources = ut::tmpDir() + "/Res.bundle";
  harness::writeInfoPlist(resources + "/Contents/Info.plist",
                          "com.example.res", "Missing");
  REQUIRE(ut::writeFile(resources + "/Contents/Resources/a.txt", "a"));
  ut::RunResult result = harness::runCodesign({"-s", "-", resources});
  CHECK_EQ(result.exitCode, 0);
  CHECK_EQ(harness::runCodesign({"-v", resources}).exitCode, 0);

  // A PowerPC static framework: a universal archive is code that is signed
  // as it is, as a bundle without a Mach-O executable, not as nested Mach-O
  // code.
  const std::string archive = fatArchive();
  const std::string path = ut::tmpDir() + "/Static.bundle";
  harness::writeInfoPlist(path + "/Contents/Info.plist", "com.example.static",
                          "Static");
  REQUIRE(ut::writeFile(path + "/Contents/MacOS/Static", archive));
  result = harness::runCodesign({"-s", "-", "-v", path});
  CHECK_EQ(result.exitCode, 0);
  CHECK_EQ(result.err,
           path + ": signed bundle with generic [com.example.static]\n");
  CHECK(readText(path + "/Contents/MacOS/Static") == archive);
  CHECK_EQ(harness::runCodesign({"-v", "--strict", path}).exitCode, 0);

  // Changed after signing.
  REQUIRE(ut::writeFile(path + "/Contents/MacOS/Static", archive + "\n"));
  CHECK_EQ(harness::runCodesign({"-v", path}).exitCode, 1);
  REQUIRE(ut::writeFile(path + "/Contents/MacOS/Static", archive));

  // The same file with Mach-O slices is code: a bundle with a main
  // executable and the PowerPC architectures.
  const std::string code = ut::tmpDir() + "/Code.bundle";
  harness::writeInfoPlist(code + "/Contents/Info.plist", "com.example.code",
                          "Code");
  REQUIRE(ut::writeFile(code + "/Contents/MacOS/Code",
                        readText(harness::copyMachO("universal-ppc"))));
  result = harness::runCodesign({"-s", "-", "-v", code});
  CHECK_EQ(result.exitCode, 0);
  CHECK_CONTAINS(result.err,
                 "signed bundle with Mach-O universal (i386 ppc)");
}

TEST("detached signatures of PowerPC files") {
  for (const char *name :
       {"ppc-exe", "ppc64-exe", "universal-ppc", "universal-i386-ppc",
        "universal64-ppc64"}) {
    ut::Context context(name);
    const std::string path = harness::copyMachO(name, "tool");
    const std::string sig = path + ".sig";
    const std::string original = readText(path);

    ut::RunResult result =
        harness::runCodesign({"-s", "-", "-D", sig, path});
    REQUIRE(result.exitCode == 0);
    CHECK(readText(path) == original);
    CHECK(ut::pathExists(sig));
    CHECK_EQ(harness::runCodesign({"-v", "-D", sig, path}).exitCode, 0);
    CHECK_EQ(harness::runCodesign({"-v", path}).exitCode, 1);
    CHECK_CONTAINS(harness::runCodesign({"-dv", "-D", sig, path}).err,
                   "location=explicit detached");

    // A changed file fails against the same signature.
    std::string changed = original;
    changed[changed.size() - 1] ^= 1;
    changed[0x2000] ^= 1;
    REQUIRE(ut::writeFile(path, changed));
    CHECK_EQ(harness::runCodesign({"-v", "-D", sig, path}).exitCode, 1);
  }
}

TEST("objects and archives of PowerPC stay generic with --detached") {
  // An archive and a relocatable object are signed as plain files when
  // they are detached, also in a universal file with PowerPC slices.
  const std::string path = ut::tmpDir() + "/lib.a";
  const std::string sig = path + ".sig";
  REQUIRE(ut::writeFile(path, "!<arch>\n" + std::string(8192, 'x')));
  REQUIRE(harness::runCodesign({"-s", "-", "-P", "4096", "-D", sig, path})
              .exitCode == 0);
  CHECK_EQ(harness::runCodesign({"-v", "-D", sig, path}).exitCode, 0);

  // A big-endian object file: MH_OBJECT in the byte order of the file.
  util::Bytes object = harness::readMachO("ppc-exe");
  util::writeBE32(object.data() + 12, macho::FileTypeObject);
  const std::string objectPath = ut::tmpDir() + "/obj.o";
  REQUIRE(ut::writeFile(objectPath, util::toString(object)));
  CHECK_EQ(harness::runCodesign({"-s", "-", objectPath}).exitCode, 1);
  const std::string objectSig = objectPath + ".sig";
  CHECK_EQ(harness::runCodesign({"-s", "-", "-P", "4096", "-D", objectSig,
                                 objectPath}).exitCode,
           0);
}

TEST("damaged PowerPC files are not signed and stay unchanged") {
  struct Case {
    const char *name;
    std::string fixture;
    size_t offset;   // of a big-endian 32-bit value to write
    uint32_t value;
  };

  const Case cases[] = {
      {"sizeofcmds too large", "ppc-exe", 20, 0x7fffffff},
      {"ncmds too large", "ppc-exe", 16, 100},
      {"first command size 0", "ppc64-exe", 36, 0},
      {"first command size odd", "ppc64-exe", 36, 73},
      {"segment outside", "ppc64-exe", 104 + 40, 0x7fff0000},
  };

  for (const Case &c : cases) {
    ut::Context context(c.name);
    const std::string path = harness::copyMachO(c.fixture, "bad");
    std::string data = readText(path);
    util::Bytes bytes = util::toBytes(data);
    util::writeBE32(bytes.data() + c.offset, c.value);
    data = util::toString(bytes);
    REQUIRE(ut::writeFile(path, data));
    const ut::RunResult result = harness::runCodesign({"-s", "-", path});
    CHECK_EQ(result.exitCode, 1);
    CHECK(readText(path) == data);
    CHECK(!ut::pathExists(path + ".sig"));
  }

  // Truncated headers of both widths.
  for (const char *fixture : {"ppc-exe", "ppc64-exe"}) {
    ut::Context context(fixture);
    const std::string path = harness::copyMachO(fixture, "cut");
    const std::string data = readText(path).substr(0, 24);
    REQUIRE(ut::writeFile(path, data));
    CHECK_EQ(harness::runCodesign({"-s", "-", path}).exitCode, 1);
    CHECK(readText(path) == data);
  }

  // A universal file whose PowerPC slice is outside of the file, and one
  // with a byte-swapped slice offset.
  const std::string fat = harness::copyMachO("universal-ppc", "fat");
  util::Bytes bytes = util::toBytes(readText(fat));
  util::writeBE32(bytes.data() + 16, 0x7fff0000);
  REQUIRE(ut::writeFile(fat, util::toString(bytes)));
  ut::RunResult result = harness::runCodesign({"-s", "-", fat});
  CHECK_EQ(result.exitCode, 1);
  CHECK(readText(fat) == util::toString(bytes));
  result = harness::runCodesign({"-v", fat});
  CHECK_EQ(result.exitCode, 1);

  // A signature range that does not fit into the file.
  const std::string signedPath = harness::copyMachO("ppc-exe", "signed");
  REQUIRE(harness::runCodesign({"-s", "-", signedPath}).exitCode == 0);
  bytes = util::toBytes(readText(signedPath));
  const uint64_t commandsEnd = harness::machoNumber("ppc-exe", "commands_end");
  util::writeBE32(bytes.data() + commandsEnd + 12, 0x7ffffff0);
  REQUIRE(ut::writeFile(signedPath, util::toString(bytes)));
  result = harness::runCodesign({"-v", signedPath});
  CHECK_EQ(result.exitCode, 1);
  CHECK(readText(signedPath) == util::toString(bytes));
  result = harness::runCodesign({"-f", "-s", "-", signedPath});
  CHECK_EQ(result.exitCode, 1);
  CHECK(readText(signedPath) == util::toString(bytes));
}
