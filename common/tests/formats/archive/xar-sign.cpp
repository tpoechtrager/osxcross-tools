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

#include "common/formats/archive/xar-sign.h"

#include <ctime>

#include "common/crypto/crypto.h"
#include "common/formats/archive/xar-signature.h"
#include "common/formats/compress/zlib.h"
#include "common/tests/harness/certificates.h"
#include "common/tests/harness/openssl.h"
#include "common/tests/harness/python.h"
#include "common/tests/harness/sinks.h"
#include "common/tests/harness/timestamps.h"
#include "test-framework/files.h"
#include "test-framework/test.h"

// Archives are signed here and read back by the XAR reader, and by a Python
// script that parses the header, the table and the heap on its own.

namespace {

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

std::string sha1Hex(const std::string &data) {
  return util::toHex(crypto::hash(crypto::SHA1, util::toBytes(data)));
}

// An unsigned archive: two members (the second after a gap), an extended
// attribute, a directory, an unknown element and attribute. 'table' is
// the text between <toc> and </toc>.
std::string makeArchive(const std::string &table, const std::string &heap) {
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

const std::string Payload = "payload of the package";
const std::string Script = "#!/bin/sh\nexit 0\n";

std::string fileElement(const std::string &id, const std::string &name,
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

// Heap: 5 bytes of junk, Payload, 3 bytes of gap, Script.
std::string unsignedArchive() {
  const std::string heap =
      "JUNK!" + Payload + "gap" + Script;
  return makeArchive("<creation-time>2020-01-01T00:00:00</creation-time>" +
                         fileElement("1", "Payload", 5, Payload) +
                         "<file id=\"2\"><name>dir</name><type>directory"
                         "</type></file>" +
                         fileElement("3", "Scripts", 5 + Payload.size() + 3,
                                     Script),
                     heap);
}

x509::Identity readIdentity(const std::string &path) {
  std::string data, error;
  REQUIRE(ut::readFile(path, data));
  x509::KeyFile contents;
  REQUIRE(x509::readKeyFile(util::toBytes(data), "", contents, error) ==
          x509::PKCS12_OK);
  const std::vector<x509::Identity> identities =
      x509::buildIdentities(contents);
  REQUIRE(identities.size() == 1);
  return identities.front();
}

struct Signed {
  std::string bytes;
  std::string pki;
};

bool sign(const std::string &input, const x509::Identity &identity,
          const cms::Timestamper &timestamper, std::string &output,
          std::string &error) {
  const util::Bytes data = util::toBytes(input);
  archive::MemorySource source(data);
  archive::XarSignSettings settings;
  settings.identity = &identity;
  settings.signingTime = 1700000000;
  settings.timestamper = timestamper;
  compress::MemorySink sink;

  if (!archive::signXar(source, settings, sink, error))
    return false;

  output = util::toString(sink.bytes);
  return true;
}

archive::XarSignatureStatus inspect(const std::string &bytes,
                                    const std::string &pki,
                                    archive::XarSignatureDetail &detail,
                                    std::string &error) {
  const util::Bytes data = util::toBytes(bytes);
  archive::MemorySource source(data);
  archive::XarReader reader;
  REQUIRE(reader.open(source, error));
  std::string root;
  REQUIRE(ut::readFile(pki + "/root.pem", root));
  x509::KeyFile contents;
  REQUIRE(x509::readKeyFile(util::toBytes(root), "", contents, error) ==
          x509::PKCS12_OK);
  archive::XarTrust trust = archive::getInstallerTrust(
      0, {contents.certificates.front().der});
  trust.time = static_cast<int64_t>(time(nullptr));
  return archive::inspectXarSignature(reader, trust, detail, error);
}

} // unnamed namespace

TEST("a package is signed with the layout of productsign") {
  harness::requirePython();
  const std::string pki = harness::makeApplePKI();
  const x509::Identity identity =
      readIdentity(pki + "/developer-id-installer-identity.pem");
  const std::string input = unsignedArchive();
  std::string output, error;
  REQUIRE(sign(input, identity, cms::Timestamper(), output, error));

  archive::XarSignatureDetail detail;
  const archive::XarSignatureStatus status =
      inspect(output, pki, detail, error);
  CHECK_EQ(error, "");
  REQUIRE(status == archive::XAR_SIGNATURE_VALID);
  CHECK_EQ(detail.policy, "Developer ID Installer");
  CHECK(detail.rsaValid && detail.cmsValid);
  CHECK_EQ(detail.certificates.size(), 3u);
  CHECK_EQ(detail.timestamp, 0);

  // The members are checked against the table, with the archive's own
  // reader.
  const util::Bytes data = util::toBytes(output);
  archive::MemorySource source(data);
  archive::XarReader reader;
  REQUIRE(reader.open(source, error));
  CHECK(archive::verifyXarMembers(reader, error));
  CHECK_EQ(reader.files().size(), 3u);

  // An independent reading of the layout.
  REQUIRE(ut::writeFile(ut::tmpDir() + "/signed.pkg", output));
  REQUIRE(ut::writeFile(ut::tmpDir() + "/payload", Payload));
  REQUIRE(ut::writeFile(ut::tmpDir() + "/script", Script));
  harness::runPython(R"(
import struct, zlib, hashlib, re
import xml.etree.ElementTree as E
d = open('signed.pkg', 'rb').read()
magic, hs, ver, tl, tu, alg = struct.unpack('>4sHHQQI', d[:28])
assert (magic, hs, ver, alg) == (b'xar!', 28, 1, 1)
ctoc = d[hs:hs + tl]
toc = zlib.decompress(ctoc)
assert len(toc) == tu
assert ctoc[:2] == b'\x78\xda'
heap = hs + tl
text = toc.decode()
assert text.startswith(
    '<?xml version="1.0" encoding="UTF-8"?>\n<xar>\n <toc>\n'
    '  <creation-time>2023-11-14T22:13:20</creation-time>\n'
    '  <checksum style="sha1">\n   <offset>0</offset>\n'
    '   <size>20</size>\n  </checksum>\n  <signature style="RSA">')
assert text.endswith('</toc>\n</xar>\n')
t = E.fromstring(toc).find('toc')
assert [c.tag for c in t][:4] == [
    'creation-time', 'checksum', 'signature', 'x-signature']
assert d[heap:heap + 20] == hashlib.sha1(ctoc).digest()
rsa = t.find('signature'); cms = t.find('x-signature')
assert (rsa.find('offset').text, rsa.find('size').text) == ('20', '256')
assert (cms.find('offset').text, cms.find('size').text) == ('276', '6144')
ns = '{http://www.w3.org/2000/09/xmldsig#}'
rc = [c.text for c in rsa.iter(ns + 'X509Certificate')]
cc = [c.text for c in cms.iter(ns + 'X509Certificate')]
assert len(rc) == 3 and cc == rc
assert all('\n' in c and not c.endswith('\n') for c in rc)
slot = d[heap + 276:heap + 276 + 6144]
assert slot[:2] == b'\x30\x80'
# members: contents at the new offsets, the unknown element and the gap kept
files = t.findall('file')
assert [f.find('name').text for f in files] == ['Payload', 'dir', 'Scripts']
assert files[0].find('unknown-thing').text == '&ok'
assert files[0].find('unknown-thing').get('kind') == 'x'
want = {'Payload': open('payload', 'rb').read(),
        'Scripts': open('script', 'rb').read()}
pos = 276 + 6144
for f in (files[0], files[2]):
    dd = f.find('data')
    off, ln = int(dd.find('offset').text), int(dd.find('length').text)
    assert off == pos, (off, pos)
    pos += ln
    assert d[heap + off:heap + off + ln] == want[f.find('name').text]
assert len(d) == heap + pos
open('digest.bin', 'wb').write(hashlib.sha1(ctoc).digest())
open('rsa.bin', 'wb').write(d[heap + 20:heap + 276])
open('cms.der', 'wb').write(slot)
)");

  // openssl checks the signatures against the digest of the table.
  const std::string dir = ut::tmpDir() + "/";
  harness::runOpenSSL({"x509", "-in", pki + "/developer-id-installer.pem",
                       "-pubkey", "-noout", "-out", dir + "pub.pem"});
  const ut::RunResult rsa = harness::runOpenSSL(
      {"pkeyutl", "-verify", "-pubin", "-inkey", dir + "pub.pem", "-in",
       dir + "digest.bin", "-sigfile", dir + "rsa.bin", "-pkeyopt",
       "digest:sha1"});
  CHECK_CONTAINS(rsa.out, "Signature Verified Successfully");
  const ut::RunResult cms = harness::runOpenSSL(
      {"cms", "-verify", "-binary", "-inform", "DER", "-in", dir + "cms.der",
       "-content", dir + "digest.bin",
       "-noverify", "-out", dir + "cms.out"});
  CHECK_CONTAINS(cms.err, "Verification successful");
}

TEST("re-signing replaces the signature and keeps the members") {
  const std::string pki = harness::makeApplePKI();
  const x509::Identity first =
      readIdentity(pki + "/developer-id-installer-identity.pem");
  const x509::Identity second =
      readIdentity(pki + "/mac-installer-identity.pem");
  std::string once, twice, error;
  REQUIRE(sign(unsignedArchive(), first, cms::Timestamper(), once, error));
  REQUIRE(sign(once, second, cms::Timestamper(), twice, error));

  archive::XarSignatureDetail detail;
  REQUIRE(inspect(twice, pki, detail, error) ==
          archive::XAR_SIGNATURE_VALID);
  CHECK_EQ(detail.policy, "3rd Party Mac Developer Installer");

  const util::Bytes data = util::toBytes(twice);
  archive::MemorySource source(data);
  archive::XarReader reader;
  REQUIRE(reader.open(source, error));
  CHECK_EQ(reader.signatureElements().size(), 2u);
  CHECK(archive::verifyXarMembers(reader, error));
}

TEST("a time-stamp token goes into a slot of 9216 bytes") {
  const std::string pki = harness::makeApplePKI();
  const x509::Identity identity =
      readIdentity(pki + "/developer-id-installer-identity.pem");
  const std::string tsa = harness::makeTestTSA();
  util::Bytes stamped;
  std::string output, error;
  REQUIRE(sign(unsignedArchive(), identity,
               [&](const util::Bytes &value, util::Bytes &token,
                   std::string &) {
                 token = harness::makeTimestampToken(tsa, value, "sha1");
                 stamped = value;
                 return true;
               },
               output, error));
  const util::Bytes data = util::toBytes(output);
  archive::MemorySource source(data);
  archive::XarReader reader;
  REQUIRE(reader.open(source, error));
  REQUIRE(reader.signatureElements().size() == 2u);
  CHECK_EQ(reader.signatureElements()[1].size, 9216u);
  CHECK_EQ(reader.signatureElements()[1].offset, 276u);

  // Too large a token does not fit: an error, and no output.
  util::Bytes big(9000, 1);
  const util::Bytes input = util::toBytes(unsignedArchive());
  archive::MemorySource inputSource(input);
  archive::XarSignSettings settings;
  settings.identity = &identity;
  settings.timestamper = [&](const util::Bytes &, util::Bytes &token,
                             std::string &) {
    token = big;
    return true;
  };
  compress::MemorySink sink;
  CHECK(!archive::signXar(inputSource, settings, sink, error));
  CHECK(sink.bytes.empty());

  settings.timestamper = [](const util::Bytes &, util::Bytes &,
                            std::string &message) {
    message = "the timestamp service is not available";
    return false;
  };
  CHECK(!archive::signXar(inputSource, settings, sink, error));
  CHECK_EQ(error, "the timestamp service is not available");
  CHECK(sink.bytes.empty());
}

TEST("tables that cannot be rewritten are refused") {
  const std::string pki = harness::makeApplePKI();
  const x509::Identity identity =
      readIdentity(pki + "/developer-id-installer-identity.pem");
  std::string output, error;
  const std::string heap = "0123456789";

  // Two members that share a range, or overlap.
  CHECK(!sign(makeArchive(fileElement("1", "a", 0, "01234") +
                              fileElement("2", "b", 0, "01234"),
                          heap),
              identity, cms::Timestamper(), output, error));
  CHECK_CONTAINS(error, "share or overlap");
  CHECK(!sign(makeArchive(fileElement("1", "a", 0, "01234") +
                              fileElement("2", "b", 3, "34567"),
                          heap),
              identity, cms::Timestamper(), output, error));
  CHECK_CONTAINS(error, "share or overlap");

  // A range outside of the archive.
  CHECK(!sign(makeArchive(fileElement("1", "a", 8, "01234"), heap), identity,
              cms::Timestamper(), output, error));
  CHECK_CONTAINS(error, "outside of the archive");

  // A heap reference of an element that is not <data> or <ea>.
  CHECK(!sign(makeArchive("<file id=\"1\"><name>a</name><odd><offset>0"
                          "</offset><length>1</length></odd></file>",
                          heap),
              identity, cms::Timestamper(), output, error));
  CHECK_CONTAINS(error, "cannot be rewritten");

  // An element with children and text.
  CHECK(!sign(makeArchive("<file id=\"1\">text<name>a</name></file>", heap),
              identity, cms::Timestamper(), output, error));
  CHECK_CONTAINS(error, "children and text");

  // An EC key, and no identity.
  const x509::Identity ec = readIdentity(pki + "/development-ec-identity.pem");
  CHECK(!sign(unsignedArchive(), ec, cms::Timestamper(), output, error));
  CHECK_EQ(error, "package signatures need an RSA key");
  CHECK(!sign(unsignedArchive(), x509::Identity(), cms::Timestamper(), output,
              error));
  CHECK_EQ(error, "no signing identity");
}
