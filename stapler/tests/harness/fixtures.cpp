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
 *  exception for OpenSSL; see stapler/COPYING.                        *
 ***********************************************************************/

#include "harness/fixtures.h"

#include <algorithm>
#include <cstring>
#include <sstream>

#include "common/base/macho/file.h"
#include "common/base/macho/image.h"
#include "common/base/util/bytes.h"
#include "common/codesign/dmg/image.h"
#include "common/codesign/signature/embedded.h"
#include "common/base/util/text.h"
#include "common/crypto/crypto.h"
#include "common/tests/harness/macho-fixtures.h"
#include "program/program.h"
#include "test-framework/files.h"
#include "test-framework/process.h"
#include "test-framework/test.h"

namespace harness {

namespace {

void addEntries(const signature::EmbeddedSignature &embedded,
                std::vector<TicketEntry> &entries) {
  for (size_t i = 0; i < embedded.directories.size(); ++i) {
    const uint8_t type = embedded.directories[i].hashType;
    util::Bytes hash =
        signature::getCDHash(embedded.directoryBlobs[i], type);
    hash.resize(20);
    entries.emplace_back(type, hash);
  }
}

} // unnamed namespace

Setup::Setup()
    : authority(makeTicketAuthority()), trust(item::getAppleTrust()) {
  trust.ticketRoots = {authority.rootDER};
  trust.send = [](const http::Request &, http::Response &,
                  std::string &error) {
    error = "no network in the tests";
    return http::RESULT_FAILED;
  };
}

std::string makeAnswer(const std::string &recordName,
                       const util::Bytes &ticket) {
  return "{\"records\":[{\"recordName\":\"" + recordName +
         "\",\"recordType\":\"DeveloperIDTicket\",\"fields\":{"
         "\"signedTicket\":{\"value\":\"" +
         util::encodeBase64(util::toString(ticket)) +
         "\",\"type\":\"BYTES\"}}}]}";
}

void Setup::answer(int status, const std::string &body) {
  trust.send = [this, status, body](const http::Request &request,
                                    http::Response &response,
                                    std::string &) {
    requests.push_back(request);
    response.status = status;
    response.body = util::toBytes(body);
    return http::RESULT_OK;
  };
}

util::Bytes Setup::makeTicket(const std::vector<TicketEntry> &entries) const {
  return signTicket(authority, makeTicketPayload(entries, trust.time));
}

Result Setup::run(const std::vector<std::string> &args) const {
  std::ostringstream out;
  std::ostringstream err;
  Result result;
  result.status = program::run(args, out, err, trust);
  result.out = out.str();
  result.err = err.str();
  return result;
}

Result Setup::staple(const std::string &path, const util::Bytes &ticket) const {
  const std::string file = ut::tmpDir() + "/supplied.ticket";
  writeBytes(file, ticket);
  return run({"staple", "--ticket", file, path});
}

std::string readText(const std::string &path) {
  std::string content;
  REQUIRE(ut::readFile(path, content));
  return content;
}

util::Bytes readBytes(const std::string &path) {
  const std::string content = readText(path);
  return util::Bytes(content.begin(), content.end());
}

void writeBytes(const std::string &path, const util::Bytes &data,
                unsigned mode) {
  REQUIRE(ut::writeFile(path, std::string(data.begin(), data.end()), mode));
}

void runCodesign(const std::vector<std::string> &args) {
  // codesign time-stamps signatures of Developer ID certificates, such as
  // those of the tests, with Apple's service by default. The tests stay
  // offline.
  std::vector<std::string> command = {UT_CODESIGN, "--timestamp=none"};
  command.insert(command.end(), args.begin(), args.end());
  const ut::RunResult result = ut::runProcess(command, {"PATH=/usr/bin:/bin"},
                                              "", "", 60);
  ut::Context context(result.err + result.startError);
  REQUIRE(result.exitCode == 0);
}

std::string makeApp(const std::string &name, const std::string &machO,
                    const std::string &digests) {
  const std::string app = ut::tmpDir() + "/" + name + ".app";
  writeBytes(app + "/Contents/MacOS/" + name, readMachO(machO), 0755);
  REQUIRE(ut::writeFile(
      app + "/Contents/Info.plist",
      "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<plist version=\"1.0\">"
      "<dict><key>CFBundleExecutable</key><string>" +
          name +
          "</string><key>CFBundleIdentifier</key><string>test.app</string>"
          "</dict></plist>\n"));
  std::vector<std::string> args = {"-f", "-s", "-"};

  if (!digests.empty())
    args.push_back("--digest-algorithm=" + digests);

  args.push_back(app);
  runCodesign(args);
  return app;
}

std::string makeImage(const std::string &name, bool sign, size_t size) {
  util::Bytes image(size, 0x11);
  util::Bytes trailer(512, 0);
  util::writeBE32(trailer.data(), 0x6b6f6c79);
  util::writeBE32(trailer.data() + 4, 4);
  util::writeBE32(trailer.data() + 8, 512);
  util::append(image, trailer);
  const std::string path = ut::tmpDir() + "/" + name;
  writeBytes(path, image);

  if (sign)
    runCodesign({"-s", "-", path});

  return path;
}

std::vector<TicketEntry> entriesOfApp(const std::string &app) {
  const std::string name =
      app.substr(app.rfind('/') + 1, app.rfind('.') - app.rfind('/') - 1);
  const util::Bytes data = readBytes(app + "/Contents/MacOS/" + name);
  macho::Container container;
  std::string error;
  REQUIRE(macho::parseContainer(data, container, error));
  std::vector<TicketEntry> entries;

  for (const macho::Slice &slice : container.slices) {
    const util::Bytes bytes(data.begin() + static_cast<long>(slice.offset),
                            data.begin() +
                                static_cast<long>(slice.offset + slice.size));
    macho::Image image;
    REQUIRE(macho::parseImage(bytes, image, error));
    signature::EmbeddedSignature embedded;
    REQUIRE(signature::readEmbeddedSignature(bytes, image, embedded, error));
    addEntries(embedded, entries);
  }

  return entries;
}

std::vector<TicketEntry> entriesOfImage(const std::string &path) {
  const util::Bytes data = readBytes(path);
  dmg::MemorySource source(data);
  dmg::Image image;
  std::string error;
  signature::EmbeddedSignature embedded;
  REQUIRE(dmg::parseUdifImage(source, image, error));
  REQUIRE(dmg::readDiskImageSignature(data, image, embedded, error));
  std::vector<TicketEntry> entries;
  addEntries(embedded, entries);
  return entries;
}

std::string recordOf(const std::vector<TicketEntry> &entries, uint8_t type) {
  for (const TicketEntry &entry : entries) {
    if (entry.first == type)
      return "2/" + std::to_string(type) + "/" + util::toHex(entry.second);
  }

  REQUIRE(false);
  return std::string();
}

std::vector<TicketEntry> entriesOfPackage(const std::string &path) {
  const util::Bytes data = readBytes(path);
  REQUIRE(data.size() > 28);
  // The header: its size, then the sizes of the compressed table.
  const size_t header = util::readBE16(data.data() + 4);
  const size_t size = static_cast<size_t>(util::readBE64(data.data() + 8));
  util::Bytes digest = crypto::hash(crypto::SHA1, data.data() + header, size);
  return {{1, digest}};
}

} // namespace harness
