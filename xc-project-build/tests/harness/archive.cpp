/***********************************************************************
 *  OSXCross xc-project-build                                          *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see xc-project-build/COPYING.               *
 ***********************************************************************/

#include "harness/archive.h"

#include "common/base/macho/macho.h"
#include "common/base/util/file.h"
#include "common/tests/harness/macho-fixtures.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

namespace harness {

namespace {

std::string key(const std::string &name, const std::string &value) {
  return "<key>" + name + "</key><string>" + value + "</string>";
}

const char *const Header = "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
                           "<plist version=\"1.0\"><dict>";
const char *const Footer = "</dict></plist>\n";

} // unnamed namespace

namespace {

void appendBE32(std::string &out, uint32_t value) {
  for (int shift = 24; shift >= 0; shift -= 8)
    out += static_cast<char>(value >> shift);
}

} // unnamed namespace

std::string combine(const std::string &arm, const std::string &intel) {
  const uint32_t first = 0x4000;
  const uint32_t second =
      first + static_cast<uint32_t>((arm.size() + 0x3fff) & ~size_t(0x3fff));
  std::string out;
  appendBE32(out, macho::MagicFat);
  appendBE32(out, 2);

  for (uint32_t value : {0x0100000cu, 0u, first,
                         static_cast<uint32_t>(arm.size()), 14u, 0x01000007u,
                         3u, second, static_cast<uint32_t>(intel.size()), 14u})
    appendBE32(out, value);

  out.resize(first);
  out += arm;
  out.resize(second);
  out += intel;
  return out;
}

void writeBundle(const std::string &path, const std::string &bundleID,
                 const std::string &machO, bool macOS) {
  std::string name = util::getBaseName(path);
  name.erase(name.rfind('.'));
  const std::string contents = macOS ? path + "/Contents" : path;
  REQUIRE(ut::makeDirs(macOS ? contents + "/MacOS" : contents));
  REQUIRE(ut::writeFile(contents + "/Info.plist",
                        Header + key("CFBundleIdentifier", bundleID) +
                            key("CFBundleExecutable", name) +
                            key("CFBundleName", name) +
                            key("CFBundlePackageType", "APPL") +
                            key("CFBundleShortVersionString", "1.0") +
                            key("CFBundleVersion", "7") + Footer));
  const util::Bytes data = readMachO(machO);
  REQUIRE(ut::writeFile((macOS ? contents + "/MacOS/" : contents + "/") + name,
                        std::string(data.begin(), data.end()), 0755));
}

std::string writeArchive(const std::string &machO, bool macOS,
                         const std::string &team) {
  const std::string path = ut::tmpDir() + "/A.xcarchive";
  writeBundle(path + "/Products/Applications/A.app", "org.example.a", machO,
              macOS);
  REQUIRE(ut::writeFile(
      path + "/Info.plist",
      Header + ("<key>ApplicationProperties</key><dict>" +
                key("ApplicationPath", "Applications/A.app") +
                key("Team", team) + "</dict>") +
          key("SchemeName", "A") + Footer));
  return path;
}

} // namespace harness
