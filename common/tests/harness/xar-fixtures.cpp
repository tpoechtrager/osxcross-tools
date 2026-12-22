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
 *  exception for OpenSSL; see common/COPYING.                         *
 ***********************************************************************/

#include "common/tests/harness/xar-fixtures.h"

#include "common/base/util/bytes.h"
#include "common/crypto/crypto.h"
#include "test-framework/test.h"

namespace harness {

const char *const PackagePayload = "payload of the package";
const char *const PackageScript = "#!/bin/sh\nexit 0\n";

namespace {

std::string sha1Hex(const std::string &data) {
  return util::toHex(crypto::hash(crypto::SHA1, util::toBytes(data)));
}

} // unnamed namespace

std::string storeZlib(const std::string &data) {
  std::string out("\x78\x01", 2);
  REQUIRE(data.size() < 65535);
  out += '\x01';
  out += static_cast<char>(data.size() & 0xff);
  out += static_cast<char>(data.size() >> 8);
  out += static_cast<char>(~data.size() & 0xff);
  out += static_cast<char>((~data.size() >> 8) & 0xff);
  out += data;
  uint32_t a = 1, b = 0;

  for (unsigned char c : data) {
    a = (a + c) % 65521;
    b = (b + a) % 65521;
  }

  const uint32_t adler = (b << 16) | a;

  for (int shift = 24; shift >= 0; shift -= 8)
    out += static_cast<char>((adler >> shift) & 0xff);

  return out;
}

std::string makeXar(const std::string &table, const std::string &heap) {
  const std::string toc =
      "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<xar><toc>" + table +
      "</toc></xar>";
  const std::string compressed = storeZlib(toc);
  std::string out("xar!\x00\x1c\x00\x01", 8);

  for (uint64_t value : {static_cast<uint64_t>(compressed.size()),
                         static_cast<uint64_t>(toc.size())})
    for (int shift = 56; shift >= 0; shift -= 8)
      out += static_cast<char>((value >> shift) & 0xff);

  out += std::string(4, '\0');
  return out + compressed + heap;
}

std::string makeFileElement(const std::string &id, const std::string &name,
                        size_t offset, const std::string &content) {
  return "<file id=\"" + id + "\"><name>" + name +
         "</name><type>file</type><unknown-thing kind=\"x\">&amp;ok"
         "</unknown-thing><data><length>" +
         std::to_string(content.size()) + "</length><offset>" +
         std::to_string(offset) + "</offset><size>" +
         std::to_string(content.size()) +
         "</size><encoding style=\"application/octet-stream\"/>"
         "<archived-checksum style=\"sha1\">" + sha1Hex(content) +
         "</archived-checksum><extracted-checksum style=\"sha1\">" +
         sha1Hex(content) + "</extracted-checksum></data></file>";
}

std::string makeUnsignedPackage() {
  const std::string payload = PackagePayload, script = PackageScript;
  // Heap: 5 bytes of junk, the payload, 3 bytes of gap, the script.
  const std::string heap = "JUNK!" + payload + "gap" + script;
  return makeXar("<creation-time>2020-01-01T00:00:00</creation-time>" +
                     makeFileElement("1", "Payload", 5, payload) +
                     "<file id=\"2\"><name>dir</name><type>directory"
                     "</type></file>" +
                     makeFileElement("3", "Scripts", 5 + payload.size() + 3,
                                     script),
                 heap);
}

std::string makeCmsPackage(
    const std::function<std::string(const std::string &digest)> &sign) {
  const size_t slot = 9216, digestSize = 20;
  const std::string payload = PackagePayload;
  const std::string start = makeXar(
      "<checksum style=\"sha1\"><offset>0</offset><size>20</size></checksum>"
      "<x-signature style=\"CMS\"><offset>20</offset><size>" +
          std::to_string(slot) + "</size></x-signature>" +
          makeFileElement("1", "Payload", digestSize + slot, payload),
      std::string());
  const std::string digest = util::toString(
      crypto::hash(crypto::SHA1, util::toBytes(start.substr(28))));
  std::string cms = sign(digest);
  REQUIRE(cms.size() <= slot);
  cms.resize(slot, '\0');
  return start + digest + cms + payload;
}

} // namespace harness
