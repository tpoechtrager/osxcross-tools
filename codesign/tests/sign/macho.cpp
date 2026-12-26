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

#include "sign/macho.h"

#include "harness/csverify.h"
#include "common/tests/harness/macho-fixtures.h"
#include "common/base/macho/file.h"
#include "common/base/macho/image.h"
#include "common/base/macho/macho.h"
#include "common/codesign/blob/blob.h"
#include "common/codesign/signature/code-directory.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace {

// Signs macho/<name> with the options, writes it to the temporary directory
// and checks it with csverify.py.
harness::SignatureCheck signAndCheck(const std::string &name,
                                     const sign::Options &options,
                                     util::Bytes *signedData = nullptr) {
  util::Bytes data = harness::readMachO(name);
  std::string error;

  if (!sign::signMachO(data, name, options, error))
    FAIL("cannot sign " + name + ": " + error);

  const std::string path = ut::tmpDir() + "/" + name;
  REQUIRE(ut::writeFile(path, util::toString(data), 0755));

  if (signedData)
    *signedData = data;

  return harness::checkSignature(path);
}

std::string uuidSuffix(const std::string &hexByte) {
  std::string uuid;

  for (int i = 0; i < 16; ++i)
    uuid += hexByte;

  return "-55554944" + uuid;
}

// A signer without team ID, with the requirements of an ad-hoc signature and
// a CMS signature of a few bytes.
class PlainSigner : public sign::Signer {
public:
  std::string getTeamID() const override { return std::string(); }

  bool getDesignatedRequirement(const std::string &, util::Bytes &set,
                                std::string &) const override {
    set = blob::makeSuperBlob(blob::MagicRequirements,
                              std::vector<blob::Entry>());
    return true;
  }

  bool sign(const std::vector<util::Bytes> &, const std::vector<uint8_t> &,
            util::Bytes &cms, std::string &) const override {
    cms.assign(100, 0);
    return true;
  }
};

const std::string Entitlements =
    "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
    "<plist version=\"1.0\"><dict>"
    "<key>com.apple.security.get-task-allow</key><true/>"
    "<key>keychain-access-groups</key><array><string>A.b</string></array>"
    "</dict></plist>\n";

} // unnamed namespace

TEST("ad-hoc signatures of every fixture") {
  for (const std::string &name : harness::signableMachOs()) {
    ut::Context context(name);
    const harness::SignatureCheck check = signAndCheck(name, sign::Options());
    CHECK_EQ(check.errors, "");
    CHECK(check.isValid());

    // 16 KiB pages for 64-bit ARM, but not for tvOS and iOS before 16;
    // SHA-1, too, for macOS before 10.11.4, iOS before 11 and watchOS
    // before 12. Without a version command, Apple's codesign signs with
    // SHA-256 only (macOS 27.3) and writes CodeDirectory version 0x20100
    // without the executable segment.
    const bool noVersion = name.find("noversion") != std::string::npos;
    const uint64_t cpuType = harness::machoNumber(name, "cputype");
    const bool arm64 = (cpuType == macho::CPUTypeARM64 ||
                        cpuType == macho::CPUTypeARM6432) &&
                       name != "arm64-tvos" && name != "arm64-ios";
    const bool old = name == "x86_64-versionmin" ||
                     name == "armv7-versionmin" || name == "arm64_32-exe" ||
                     name == "armv7k-exe" ||
                     (!noVersion && name.compare(0, 3, "ppc") == 0);
    const std::string cd = old ? "0.cd1." : "0.cd0.";
    CHECK_EQ(check.get("0.cd0.hash_type"), old ? "1" : "2");
    CHECK_EQ(check.get(cd + "hash_type"), "2");
    CHECK_EQ(check.has("0.cd1.identifier"), old);
    CHECK_EQ(check.get("0.slots"), old ? "0,2,4096,65536" : "0,2,65536");
    CHECK_EQ(check.get(cd + "page_size"), arm64 ? "16384" : "4096");
    CHECK_EQ(check.get(cd + "version"), noVersion ? "131328" : "132096");
    CHECK_EQ(check.get(cd + "flags"), "2");
    CHECK_EQ(check.get(cd + "nspecial"), "2");
    CHECK_EQ(check.get("0.cms_size"), "0");
    CHECK_EQ(check.get("0.requirements"), "fade0c010000000c00000000");

    const bool executable = harness::machoNumber(name, "filetype") == 2;
    if (!noVersion)
      CHECK_EQ(check.get(cd + "exec_seg"),
               "0," + std::to_string(harness::machoNumber(name, "text_size")) +
                   (executable ? ",1" : ",0"));

    if (name == "arm64-infoplist" || name == "ppc-infoplist")
      CHECK_EQ(check.get(cd + "identifier"), "com.example.tool");
    else if (name == "arm64-nouuid-name")
      CHECK_EQ(check.get(cd + "identifier"),
               "arm64-nouuid-name-55554944000102030405060708090a0b0c0d0e0f");
    else
      CHECK_EQ(check.get(cd + "identifier"), name + uuidSuffix("11"));
  }
}

TEST("every architecture of a universal file is signed") {
  for (const char *name :
       {"universal", "universal3", "universal64", "universal-ios",
        "universal-ppc", "universal-i386-ppc", "universal-ppc-ppc64",
        "universal64-ppc64"}) {
    ut::Context context(name);
    util::Bytes data;
    const harness::SignatureCheck check =
        signAndCheck(name, sign::Options(), &data);
    CHECK_EQ(check.errors, "");

    macho::Container container;
    std::string error;
    REQUIRE(macho::parseContainer(data, container, error));
    CHECK(container.fat);
    CHECK_EQ(container.fat64, std::string(name) == "universal64" ||
                                  std::string(name) == "universal64-ppc64");

    for (size_t i = 0; i < container.slices.size(); ++i) {
      const std::string prefix = std::to_string(i) + ".cd0.";
      CHECK_EQ(check.get(prefix + "identifier"),
               std::string(name) + uuidSuffix("11"));
      CHECK_EQ(container.slices[i].offset %
                   (uint64_t(1) << container.slices[i].align),
               0u);
    }
  }
}

TEST("identifier, prefix, flags, runtime and entitlements") {
  sign::Options options;
  options.identifier = "com.example.given";
  options.hasFlags = true;
  options.flags = signature::FlagRuntime | signature::FlagForceKill;
  options.hasEntitlements = true;
  options.entitlements = Entitlements;
  harness::SignatureCheck check = signAndCheck("arm64-exe", options);
  CHECK_EQ(check.errors, "");
  CHECK_EQ(check.get("0.cd0.identifier"), "com.example.given");
  CHECK_EQ(check.get("0.cd0.flags"), std::to_string(0x10202));
  CHECK_EQ(check.get("0.cd0.version"), std::to_string(0x20500));
  CHECK_EQ(check.get("0.cd0.runtime"), std::to_string(0x000e0000));
  CHECK_EQ(check.get("0.cd0.nspecial"), "7");
  CHECK_EQ(check.get("0.slots"), "0,2,5,7,65536");

  options = sign::Options();
  options.prefix = "org.example.";
  options.hasFlags = true;
  options.flags = signature::FlagRuntime;
  options.hasRuntimeVersion = true;
  options.runtimeVersion = 0x000f0200;
  check = signAndCheck("x86_64-dylib", options);
  CHECK_EQ(check.get("0.cd0.identifier"), "org.example.x86_64-dylib");
  CHECK_EQ(check.get("0.cd0.runtime"), std::to_string(0x000f0200));
}

TEST("entitlements only go into executables") {
  // Apple's codesign on macOS 26 leaves them out of dylibs and bundles
  // (MH_BUNDLE).
  for (const char *name : {"arm64-dylib", "arm64-bundle", "x86_64-dylib"}) {
    ut::Context context(name);
    sign::Options options;
    options.hasEntitlements = true;
    options.entitlements = Entitlements;
    harness::SignatureCheck check = signAndCheck(name, options);
    CHECK_EQ(check.get("0.slots"), "0,2,65536");

    options.forceLibraryEntitlements = true;
    check = signAndCheck(name, options);
    CHECK_EQ(check.get("0.slots"), "0,2,5,7,65536");
  }
}

TEST("entitlements set flags of the executable segment") {
  sign::Options options;
  options.hasEntitlements = true;
  options.entitlements =
      "<plist><dict><key>get-task-allow</key><true/></dict></plist>";
  harness::SignatureCheck check = signAndCheck("arm64-exe", options);
  CHECK_EQ(check.get("0.cd0.exec_seg"),
           "0," + std::to_string(harness::machoNumber("arm64-exe",
                                                      "text_size")) +
               ",17");

  // A library with --force-library-entitlements gets them, too, as in
  // Apple's Security-61901.120.67.
  options.forceLibraryEntitlements = true;
  check = signAndCheck("arm64-dylib", options);
  CHECK_EQ(check.get("0.cd0.exec_seg"),
           "0," + std::to_string(harness::machoNumber("arm64-dylib",
                                                      "text_size")) +
               ",16");
}

TEST("page size, hash types and a code limit in one page") {
  sign::Options options;
  options.hasPageSize = true;
  options.pageSize = 0;
  options.hashTypes = {signature::HashTypeSHA384, signature::HashTypeSHA1,
                       signature::HashTypeSHA256Truncated};
  harness::SignatureCheck check = signAndCheck("x86_64-big", options);
  CHECK_EQ(check.errors, "");
  CHECK_EQ(check.get("0.cd0.ncode"), "1");
  CHECK_EQ(check.get("0.cd0.page_size"), "0");
  CHECK_EQ(check.get("0.cd0.hash_type"), "4");
  CHECK_EQ(check.get("0.cd1.hash_type"), "1");
  CHECK_EQ(check.get("0.cd2.hash_type"), "3");
  CHECK_EQ(check.get("0.slots"), "0,2,4096,4097,65536");

  options = sign::Options();
  options.hasPageSize = true;
  options.pageSize = 0x10000;
  check = signAndCheck("arm64-big", options);
  CHECK_EQ(check.errors, "");
  CHECK_EQ(check.get("0.cd0.page_size"), "65536");
}

TEST("the space for the signature is the one of Apple's codesign") {
  // The sizes of LC_CODE_SIGNATURE that Apple's codesign on macOS 27.3
  // wrote with -s - for the fixtures, copied to "s-fx-<name>". The name
  // goes into the identifier and so into the size.
  struct Case {
    const char *name;
    uint32_t size;
  };

  const Case cases[] = {
      {"arm64-exe", 368},         {"arm64-infoplist", 336},
      {"arm64-big", 1040},        {"x86_64-exe", 480},
      {"x86_64-big", 3296},       {"i386-exe", 464},
      {"x86_64-versionmin", 800}, {"armv7-versionmin", 800},
  };

  for (const Case &c : cases) {
    ut::Context context(c.name);
    util::Bytes data = harness::readMachO(c.name);
    std::string error;
    REQUIRE(sign::signMachO(data, std::string("s-fx-") + c.name,
                            sign::Options(), error));
    const std::string path = ut::tmpDir() + "/" + c.name;
    REQUIRE(ut::writeFile(path, util::toString(data)));

    const harness::SignatureCheck check = harness::checkSignature(path);
    CHECK_EQ(check.errors, "");
    CHECK_EQ(check.get("0.dataoff"),
             std::to_string(
                 util::alignUp(harness::machoNumber(c.name, "size"), 16)));
    CHECK_EQ(check.get("0.datasize"), std::to_string(c.size));
  }
}

TEST("a signature with a certificate has room for a large CMS") {
  // 18000 bytes for the CMS signature. With the identifier that the ad-hoc
  // signature gets, the size is the one of macOS 26.0, which reserved them
  // for ad-hoc signatures, too.
  const PlainSigner signer;
  sign::Options options;
  options.signer = &signer;
  options.identifier = "s-fx-arm64-exe" + uuidSuffix("00");
  util::Bytes data = harness::readMachO("arm64-exe");
  std::string error;
  REQUIRE(sign::signMachO(data, "s-fx-arm64-exe", options, error));
  const std::string path = ut::tmpDir() + "/arm64-exe";
  REQUIRE(ut::writeFile(path, util::toString(data)));
  CHECK_EQ(harness::checkSignature(path).get("0.datasize"), "18368");
}

TEST("universal files are laid out as by Apple's codesign") {
  // What Apple's codesign on macOS 27.3 wrote for the fixture, copied to
  // "s-fx-universal3", with -s -.
  util::Bytes data = harness::readMachO("universal3");
  std::string error;
  REQUIRE(sign::signMachO(data, "s-fx-universal3", sign::Options(), error));
  macho::Container container;
  REQUIRE(macho::parseContainer(data, container, error));
  REQUIRE(container.slices.size() == 3);
  CHECK_EQ(container.slices[0].offset, 16384u);
  CHECK_EQ(container.slices[1].offset, 49152u);
  CHECK_EQ(container.slices[2].offset, 98304u);

  for (const macho::Slice &slice : container.slices)
    CHECK_EQ(slice.align, 14u);

  CHECK_EQ(data.size(), 132480u);
}

// 4 GiB files are too large for a test, so the limit is lowered.
TEST("a universal file that would pass its limit is not written") {
  const util::Bytes original = harness::readMachO("universal3");
  util::Bytes data = original;
  std::string error;
  sign::Options options;
  // The signed file has 132480 bytes.
  options.universalLimit = 132479;
  CHECK(!sign::signMachO(data, "s-fx-universal3", options, error));
  CHECK_EQ(error,
           "the universal file would be too large for its 32-bit header");
  CHECK(data == original);

  options.universalLimit = 132480;
  REQUIRE(sign::signMachO(data, "s-fx-universal3", options, error));

  const util::Bytes signedData = data;
  util::Bytes removed = data;
  REQUIRE(sign::removeMachOSignature(removed, error));
  CHECK(!sign::removeMachOSignature(data, error, removed.size() - 1));
  CHECK_EQ(error,
           "the universal file would be too large for its 32-bit header");
  CHECK(data == signedData);
  CHECK(sign::removeMachOSignature(data, error, removed.size()));
  CHECK(data == removed);
}

TEST("a signature is replaced only with force, except a linker's") {
  sign::Options options;
  options.hasEntitlements = true;
  options.entitlements = Entitlements;
  options.identifier = "first";
  util::Bytes data = harness::readMachO("arm64-exe");
  std::string error;
  REQUIRE(sign::signMachO(data, "arm64-exe", options, error));
  const util::Bytes first = data;

  CHECK(!sign::signMachO(data, "arm64-exe", sign::Options(), error));
  CHECK_EQ(error, "is already signed");
  CHECK(data == first);

  // With --preserve-metadata, the old values stay.
  sign::Options again;
  again.force = true;
  again.preserve = sign::PreserveIdentifier | sign::PreserveEntitlements;
  REQUIRE(sign::signMachO(data, "arm64-exe", again, error));
  CHECK(data == first);

  again.preserve = 0;
  REQUIRE(sign::signMachO(data, "arm64-exe", again, error));
  const std::string path = ut::tmpDir() + "/resigned";
  REQUIRE(ut::writeFile(path, util::toString(data)));
  const harness::SignatureCheck check = harness::checkSignature(path);
  CHECK_EQ(check.errors, "");
  CHECK_EQ(check.get("0.cd0.identifier"), "arm64-exe" + uuidSuffix("11"));
  CHECK_EQ(check.get("0.slots"), "0,2,65536");
  // The signature keeps its place, and the file shrinks with it.
  CHECK_EQ(check.get("0.dataoff"),
           std::to_string(harness::machoNumber("arm64-exe", "size")));
}

TEST("the same input gives the same signature") {
  util::Bytes a = harness::readMachO("universal3");
  util::Bytes b = a;
  std::string error;
  REQUIRE(sign::signMachO(a, "x", sign::Options(), error));
  REQUIRE(sign::signMachO(b, "x", sign::Options(), error));
  CHECK(a == b);
}

TEST("removing the signature gives the file before") {
  for (const char *name : {"arm64-exe", "i386-exe"}) {
    ut::Context context(name);
    const util::Bytes original = harness::readMachO(name);
    util::Bytes data = original;
    std::string error;
    REQUIRE(sign::signMachO(data, name, sign::Options(), error));
    REQUIRE(sign::removeMachOSignature(data, error));
    REQUIRE(data.size() == original.size());

    // Only the size of __LINKEDIT in memory stays the one of the signed
    // file, as with Apple's codesign.
    macho::Image image;
    REQUIRE(macho::parseImage(original, image, error));
    const size_t vmSize = image.findSegment("__LINKEDIT")->commandOffset +
                          (image.is64 ? 32 : 28);
    size_t differences = 0;

    for (size_t i = 0; i < data.size(); ++i)
      differences += data[i] != original[i] &&
                     (i < vmSize || i >= vmSize + (image.is64 ? 8 : 4));

    CHECK_EQ(differences, 0u);

    // Without a signature, nothing changes, and it is no error.
    const util::Bytes before = data;
    CHECK(sign::removeMachOSignature(data, error));
    CHECK(data == before);
  }
}

TEST("files that cannot be signed") {
  util::Bytes data = harness::readMachO("arm64-object");
  std::string error;
  CHECK(!sign::signMachO(data, "o", sign::Options(), error));
  CHECK_EQ(error, "only executables, libraries and bundles can be signed");

  data = harness::readMachO("arm64-noroom");
  CHECK(!sign::signMachO(data, "o", sign::Options(), error));
  CHECK_CONTAINS(error, "-headerpad");

  data = util::toBytes("#!/bin/sh\n");
  CHECK(!sign::signMachO(data, "o", sign::Options(), error));
  CHECK_EQ(error, "not a Mach-O file");
}

TEST("default hash types and page sizes") {
  // The rules of Apple's Security-61901.120.67 (macOS 26.5).
  struct Case {
    uint32_t cpuType;
    uint32_t platform;
    uint32_t minOS;
    uint32_t pageSize;
    bool sha1;
  };

  const Case cases[] = {
      {macho::CPUTypeX8664, macho::PlatformMacOS, 0x000a0b03, 0x1000, true},
      {macho::CPUTypeX8664, macho::PlatformMacOS, 0x000a0b04, 0x1000, false},
      {macho::CPUTypeARM64, macho::PlatformMacOS, 0x000b0000, 0x4000, false},
      {macho::CPUTypeARM64, macho::PlatformIOS, 0x000a0300, 0x1000, true},
      {macho::CPUTypeARM64, macho::PlatformIOS, 0x000b0000, 0x1000, false},
      {macho::CPUTypeARM64, macho::PlatformIOS, 0x000f0700, 0x1000, false},
      {macho::CPUTypeARM64, macho::PlatformIOS, 0x00100000, 0x4000, false},
      {macho::CPUTypeARM, macho::PlatformIOS, 0x00100000, 0x1000, false},
      {macho::CPUTypeARM64, macho::PlatformTVOS, 0x000a0000, 0x1000, true},
      {macho::CPUTypeARM64, macho::PlatformTVOS, 0x00110000, 0x1000, false},
      {macho::CPUTypeARM6432, macho::PlatformWatchOS, 0x00080000, 0x1000,
       true},
      {macho::CPUTypeARM6432, macho::PlatformWatchOS, 0x00090000, 0x4000,
       true},
      {macho::CPUTypeARM64, macho::PlatformWatchOS, 0x000b0000, 0x4000, true},
      {macho::CPUTypeARM64, macho::PlatformWatchOS, 0x001a0000, 0x4000,
       false},
      {macho::CPUTypeARM64, macho::PlatformIOSSimulator, 0x000a0000, 0x4000,
       false},
      {macho::CPUTypeARM64, macho::PlatformVisionOS, 0x00010000, 0x4000,
       false},
  };

  for (const Case &c : cases) {
    ut::Context context(std::to_string(c.cpuType) + " " +
                        std::to_string(c.platform) + " " +
                        std::to_string(c.minOS));
    macho::Image image;
    image.cpuType = c.cpuType;
    image.buildVersions.assign(1, macho::BuildVersion{c.platform, c.minOS, 0});
    CHECK_EQ(sign::getDefaultPageSize(image), c.pageSize);
  }
}

TEST("SHA-1 for all architectures if one of them needs it") {
  // Apple's codesign on macOS 26 signed both slices of x86_64 for macOS
  // 10.9 and arm64 for macOS 11 with SHA-1 and SHA-256.
  macho::Container container;
  container.fat = true;
  container.slices.resize(2);
  container.slices[0].cpuType = macho::CPUTypeX8664;
  container.slices[0].cpuSubtype = macho::CPUSubtypeX86All;
  container.slices[1].cpuType = macho::CPUTypeARM64;
  util::Bytes data = macho::assemble(
      container, {harness::readMachO("x86_64-versionmin"),
                  harness::readMachO("arm64-exe")});
  CHECK(sign::getDefaultHashTypes(data) ==
        std::vector<uint8_t>({signature::HashTypeSHA1,
                              signature::HashTypeSHA256}));

  std::string error;
  REQUIRE(sign::signMachO(data, "fat", sign::Options(), error));
  const std::string path = ut::tmpDir() + "/fat";
  REQUIRE(ut::writeFile(path, util::toString(data)));
  const harness::SignatureCheck check = harness::checkSignature(path);
  CHECK_EQ(check.errors, "");
  CHECK_EQ(check.get("1.cd0.hash_type"), "1");
  CHECK_EQ(check.get("1.cd1.hash_type"), "2");

  CHECK(sign::getDefaultHashTypes(harness::readMachO("universal")) ==
        std::vector<uint8_t>({signature::HashTypeSHA256}));
  CHECK(sign::getDefaultHashTypes(util::toBytes("#!/bin/sh\n")) ==
        std::vector<uint8_t>({signature::HashTypeSHA256}));
}

TEST("LC_BUILD_VERSION decides even after LC_VERSION_MIN_MACOSX") {
  // libclang_rt.ubsan_osx_dynamic.dylib of Xcode 27.3: its x86_64 slices
  // have LC_VERSION_MIN_MACOSX 10.10, then LC_BUILD_VERSION for Mac
  // Catalyst 13.0. Apple's codesign on macOS 26 read the latter and
  // signed with SHA-256 only (MachOBase::version()).
  const util::Bytes data = harness::readMachO("x86_64-versionmin-catalyst");
  CHECK(sign::getDefaultHashTypes(data) ==
        std::vector<uint8_t>({signature::HashTypeSHA256}));
}
