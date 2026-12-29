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

// libFuzzer targets for the parsers of common/. Each target is built into a
// program of its own (see Makefile), with -DFUZZ_TARGET_<NAME>. Errors in the
// input are fine; crashes, hangs and sanitizer reports are not.

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <vector>

#include "common/base/http/http.h"
#include "common/base/macho/archive.h"
#include "common/base/macho/edit.h"
#include "common/base/macho/file.h"
#include "common/base/macho/image.h"
#include "common/base/plist/openstep.h"
#include "common/base/plist/load.h"
#include "common/base/plist/plist.h"
#include "common/base/util/bytes.h"
#include "common/base/util/regex.h"
#include "common/codesign/blob/blob.h"
#include "common/codesign/requirements/requirements.h"
#include "common/codesign/signature/code-directory.h"
#include "common/codesign/signature/constraints.h"
#include "common/codesign/signature/detached.h"
#include "common/codesign/signature/embedded.h"
#include "common/codesign/signature/resources.h"
#include "common/codesign/signature/entitlements.h"
#include "common/codesign/signature/slots.h"
#include "common/crypto/cms/cms.h"
#include "common/crypto/der/der.h"
#include "common/crypto/x509/pkcs12.h"
#include "common/crypto/x509/x509.h"
#include "common/formats/archive/cpio.h"
#include "common/formats/archive/macbinary.h"
#include "common/formats/archive/pbzx.h"
#include "common/formats/archive/source.h"
#include "common/formats/archive/pkg.h"
#include "common/formats/archive/xar-member.h"
#include "common/formats/archive/xar-signature.h"
#include "common/formats/archive/xar.h"
#include "common/formats/compress/adc.h"
#include "common/formats/compress/lzbitmap.h"
#include "common/formats/compress/lzvn.h"
#include "common/formats/compress/sink.h"
#include "common/formats/compress/xz.h"
#include "common/formats/compress/zlib.h"
#include "common/formats/image/bitmap-ops.h"
#include "common/formats/image/color-profile.h"
#include "common/formats/image/disk-copy.h"
#include "common/formats/image/hfs-disk.h"
#include "common/formats/image/hfsplus.h"
#include "common/formats/image/jpeg-info.h"
#include "common/formats/image/partitions.h"
#include "common/formats/image/png.h"
#include "common/formats/image/raw-writer.h"
#include "common/formats/image/udif-checksum.h"
#include "common/formats/image/udif.h"
#include "common/formats/resources/app-icon.h"
#include "common/formats/resources/asset-catalog.h"
#include "common/formats/resources/string-catalog.h"
#include "common/fuzz/macbinary-crc.h"

namespace {

// Each target uses only some of the helpers.
#define FUZZ_UNUSED __attribute__((unused))

FUZZ_UNUSED void fuzzXz(const uint8_t *data, size_t size) {
  std::vector<uint8_t> out;
  std::string error;
  compress::decodeXz(data, size, out, 8u << 20, error, 64u << 20);
}

FUZZ_UNUSED void fuzzAdc(const uint8_t *data, size_t size) {
  std::vector<uint8_t> out(1u << 20);
  size_t outSize = 0;
  std::string error;
  compress::decodeAdc(data, size, out.data(), out.size(), outSize, error);

  if (outSize > out.size())
    __builtin_trap();
}

FUZZ_UNUSED void fuzzLzvn(const uint8_t *data, size_t size) {
  std::vector<uint8_t> out(1u << 20);
  size_t outSize = 0;
  std::string error;
  const bool ok =
      compress::decodeLzvn(data, size, out.data(), out.size(), outSize, error);

  if (outSize > out.size() || (!ok && error.empty()))
    __builtin_trap();

  // The same stream into a buffer that is 1 byte too small for it, if it
  // decodes: the result is "output too large" and the start of the output.
  if (ok && outSize > 0) {
    std::vector<uint8_t> small(outSize - 1);
    size_t smallSize = 0;

    if (compress::decodeLzvn(data, size, small.data(), small.size(),
                             smallSize, error) ||
        smallSize > small.size() ||
        !std::equal(small.begin(), small.begin() + smallSize, out.begin()))
      __builtin_trap();
  }
}

FUZZ_UNUSED void fuzzLzbitmap(const uint8_t *data, size_t size) {
  std::vector<uint8_t> out(1u << 18);
  size_t outSize = 0;
  std::string error;
  const bool ok = compress::decodeLzbitmap(data, size, out.data(), out.size(),
                                           outSize, error);

  if (outSize > out.size() || (!ok && error.empty()))
    __builtin_trap();

  // The same stream into a buffer of exactly its size, which ASan watches,
  // and into one that is 1 byte too small.
  if (ok && outSize > 0) {
    std::vector<uint8_t> exact(outSize);
    size_t exactSize = 0;

    if (!compress::decodeLzbitmap(data, size, exact.data(), exact.size(),
                                  exactSize, error) ||
        exactSize != outSize ||
        !std::equal(exact.begin(), exact.end(), out.begin()))
      __builtin_trap();

    std::vector<uint8_t> small(outSize - 1);
    size_t smallSize = 0;

    if (compress::decodeLzbitmap(data, size, small.data(), small.size(),
                                 smallSize, error) ||
        smallSize > small.size() ||
        !std::equal(small.begin(), small.begin() + smallSize, out.begin()))
      __builtin_trap();
  }
}

// Lists the entries of a volume and reads each file at its start, in the
// middle and at its end (so that the later blocks of a compressed file are
// decoded too), and the target of each link.
FUZZ_UNUSED void walkVolume(image::HfsVolume &volume) {
  struct Reader : public image::HfsVisitor {
    explicit Reader(const image::HfsVolume &volume) : volume(volume) {}

    Action entry(const image::HfsEntry &e) override {
      uint8_t buffer[4096];
      std::string error;
      std::string target;

      if (++count > 20000)
        return STOP;

      if (e.type == image::HfsEntry::FILE && e.size > 0) {
        const size_t piece = static_cast<size_t>(
            std::min<uint64_t>(sizeof(buffer), e.size));

        for (uint64_t offset : {uint64_t(0), e.size / 2, e.size - piece}) {
          const size_t length = static_cast<size_t>(
              std::min<uint64_t>(piece, e.size - offset));
          volume.readFile(e, offset, buffer, length, error);
        }
      } else if (e.type == image::HfsEntry::SYMLINK) {
        volume.readLink(e, target, error);
      }

      return CONTINUE;
    }

    const image::HfsVolume &volume;
    int count = 0;
  } reader(volume);

  std::string error;
  volume.walk(reader, error);
}

// A UDIF image, or a raw disk if the input is none: reads at the start, the
// end and in the middle of the disk, the partition table, the HFS volume of
// the disk and the parts that convert makes of it.
FUZZ_UNUSED void fuzzUdif(const uint8_t *data, size_t size) {
  archive::MemorySource source(data, size);
  image::UdifImage udif(1u << 20);
  std::string error;
  const archive::Source *disk = &source;

  if (udif.open(source, error)) {
    const uint64_t diskSize = udif.size();
    std::vector<uint8_t> buffer(70000);

    for (uint64_t offset :
         {uint64_t(0), diskSize / 3,
          diskSize > buffer.size() ? diskSize - buffer.size() : uint64_t(0)}) {
      size_t count = static_cast<size_t>(
          std::min<uint64_t>(buffer.size(), diskSize - offset));
      udif.read(offset, buffer.data(), count, error);
    }

    disk = &udif;
    uint64_t stored = 0;

    for (const image::UdifBlock &block : udif.blocks())
      stored += block.length;

    // A larger disk, most of it zeros, takes too long for one input, as do
    // many blocks that share stored data.
    if (diskSize <= (1u << 24) && stored <= 4 * size + (1u << 20))
      image::verifyUdif(source, udif, 1, error);
  }

  image::Disk copy;
  const bool copied = disk == &udif
                          ? image::getUdifDisk(source, udif, copy, error)
                          : image::getRawDisk(source, false, copy, error);

  if (copied && copy.sectors <= (1u << 13)) {
    compress::MemorySink sink;
    image::writeRawDisk(copy, nullptr, sink, error);
  }

  std::vector<image::Partition> partitions;
  image::readPartitions(*disk, partitions, error);
  image::HfsDisk hfs;

  if (hfs.open(*disk, error) == image::HfsDisk::OPENED)
    walkVolume(hfs.volume());
}

FUZZ_UNUSED void fuzzHfsplus(const uint8_t *data, size_t size) {
  archive::MemorySource source(data, size);
  image::HfsVolume volume;
  std::string error;

  if (volume.open(source, error))
    walkVolume(volume);
}

// Counts the bytes of a XAR member and refuses more than 'limit'.
class CountingSink : public compress::Sink {
public:
  explicit CountingSink(uint64_t limit) : count(0), limit(limit) {}

  bool write(const uint8_t *, size_t size) override {
    if (size > limit - count)
      return false;

    count += size;
    return true;
  }

  uint64_t count;

private:
  uint64_t limit;
};

// The trust of Apple's software update signatures with the certificates of
// the input as the anchors, so that inputs signed by a made-up PKI (see
// signed-xar.py) reach the chain checks and the time-stamp token: every
// certificate of a <KeyInfo> but the first (the signer) is an anchor. The
// time is the latest start of validity of these certificates, or with
// 'expired' a second after the latest end, when a signature without a
// time-stamp token passes only with expired certificates allowed.
archive::XarTrust trustOfInput(const archive::XarReader &reader,
                               bool expired) {
  archive::XarTrust trust = archive::getAppleSoftwareUpdateTrust(0);
  trust.anchors.clear();

  for (const archive::XarSignature &signature : reader.signatureElements()) {
    for (size_t i = 0; i < signature.certificates.size(); i++) {
      const util::Bytes &der = signature.certificates[i];
      x509::Certificate certificate;
      std::string error;

      if (!x509::parseCertificate(der, certificate, error))
        continue;

      const int64_t notAfter = certificate.notAfter;
      trust.time = std::max(
          trust.time,
          !expired ? certificate.notBefore
                   : notAfter + (notAfter < INT64_MAX ? 1 : 0));

      if (i > 0)
        trust.anchors.push_back(der);
    }
  }

  return trust;
}

FUZZ_UNUSED void fuzzXar(const uint8_t *data, size_t size) {
  archive::MemorySource source(data, size);
  archive::XarReader reader;
  std::string error;

  if (!reader.open(source, error))
    return;

  // At most 16 MiB of the members are decoded, so that a member that
  // expands a lot ends early.
  uint64_t decoded = 0;
  const uint64_t decodeLimit = 16u << 20;

  for (const archive::XarFile &file : reader.files()) {
    uint64_t offset, length;

    if (reader.find(file.path) == nullptr)
      __builtin_trap();

    if (file.hasData && reader.dataRange(file, offset, length, error)) {
      if (offset + length > size)
        __builtin_trap();

      archive::SliceSource window(source, offset, length);
      uint8_t byte;
      window.read(0, &byte, length != 0 ? 1 : 0, error);
    }

    // readData() stops at the <size> of the table and fails with a reason.
    CountingSink sink(decodeLimit - decoded);
    error.clear();
    const bool ok = reader.readData(file, sink, error);

    if (sink.count > file.size || (ok && sink.count != file.size) ||
        (!ok && error.empty()))
      __builtin_trap();

    decoded += sink.count;
  }

  // A prefix of a real Apple archive that holds the table and the
  // signatures is validly signed, so the result is not checked here.
  archive::XarSignatureResult result;

  if (archive::verifyXarSignature(
          reader, archive::getAppleSoftwareUpdateTrust(1800000000), result,
          error) == archive::XAR_SIGNATURE_VALID)
    archive::describeXarSignature(result, /*verdict=*/true);

  for (bool expired : {false, true}) {
    if (archive::verifyXarSignature(reader, trustOfInput(reader, expired),
                                    result, error) ==
        archive::XAR_SIGNATURE_VALID) {
      archive::describeXarSignature(result, /*verdict=*/true);
      archive::describeXarSignature(result, /*verdict=*/false);
    }
  }

  archive::verifyXarMembers(reader, error);

  // The detailed result and the installer policies, and the Payload members
  // of a package: their cpio archives are read to the end.
  archive::XarSignatureDetail detail;
  archive::inspectXarSignature(
      reader, archive::getInstallerTrust(1800000000), detail, error);
  archive::MemberChecks checks;

  for (const archive::XarFile *payload : archive::findPayloads(reader)) {
    archive::listPayload(
        reader, *payload, [](const std::string &) { return true; }, error);
    archive::checkMember(reader, source, *payload, checks, error);
  }
}

FUZZ_UNUSED void fuzzPbzx(const uint8_t *data, size_t size) {
  archive::MemorySource source(data, size);
  std::vector<archive::PbzxChunk> chunks;
  std::string error;

  if (!archive::listPbzxChunks(source, chunks, error))
    return;

  uint64_t start = 0;

  for (const archive::PbzxChunk &chunk : chunks) {
    if (chunk.start != start || chunk.offset + chunk.storedSize > size)
      __builtin_trap();

    start += chunk.size;

    // Chunks of up to 4 MiB are decoded, so that the fuzzer does not ask for
    // gigabytes.
    if (chunk.size > (4u << 20))
      continue;

    std::vector<uint8_t> out(static_cast<size_t>(chunk.size));
    archive::decodePbzxChunk(chunk, data + chunk.offset, out.data(), error);
  }
}

// Reads and skips entries by turns; checks that the data adds up.
class FuzzCpioHandler : public archive::CpioHandler {
public:
  FuzzCpioHandler() : count(0), received(0), reading(false) {}

  Action entry(const archive::CpioEntry &entry) override {
    if (entry.dataOffset < entry.headerOffset + 77 && entry.name != "")
      __builtin_trap();

    reading = (count++ & 1) == 0;
    received = 0;
    return reading ? READ_DATA : SKIP_DATA;
  }

  bool data(const archive::CpioEntry &, const uint8_t *, size_t size) override {
    if (!reading || size == 0)
      __builtin_trap();

    received += size;
    return true;
  }

  bool entryEnd(const archive::CpioEntry &entry) override {
    if (received != (reading ? entry.size : 0))
      __builtin_trap();

    return true;
  }

  size_t count;
  uint64_t received;
  bool reading;
};

FUZZ_UNUSED void fuzzCpio(const uint8_t *data, size_t size) {
  if (size < 1)
    return;

  // The first byte chooses the size of the pieces, and the start offset.
  size_t piece = 1 + (data[0] & 0x7f) * ((data[0] >> 7) ? 29 : 1);
  uint64_t start = (data[0] & 1) ? 0 : 8;
  data++;
  size--;
  FuzzCpioHandler handler;
  archive::CpioReader reader(handler);
  reader.start(start);
  std::string error;

  for (size_t pos = 0; pos < size;) {
    size_t step = std::min(piece, size - pos);

    if (!reader.feed(data + pos, step, error))
      return;

    pos += step;

    if (reader.offset() != start + pos)
      __builtin_trap();
  }
}

void checkMacBinary(const uint8_t *data, size_t size) {
  archive::MemorySource source(data, size);
  uint64_t offset, length;

  if (archive::findMacBinaryDataFork(source, offset, length) &&
      (offset < archive::MacBinaryHeaderSize || offset > size ||
       length > size - offset))
    __builtin_trap();
}

// The input as it is, and with the checksum of the header made right, which
// the fuzzer cannot compute by mutation.
FUZZ_UNUSED void fuzzMacBinary(const uint8_t *data, size_t size) {
  checkMacBinary(data, size);

  if (size >= archive::MacBinaryHeaderSize) {
    const std::vector<uint8_t> fixed = fuzz::withMacBinaryCrc(data, size);
    checkMacBinary(fixed.data(), fixed.size());
  }
}

// Walks the elements, and into the constructed ones, up to a depth that
// keeps the recursion small.
FUZZ_UNUSED void walkDER(const uint8_t *data, size_t size, int depth) {
  der::Reader reader(data, size);
  der::Element element;

  while (reader.next(element)) {
    int64_t number;
    std::string text;
    util::Bytes bytes;
    der::parseInteger(element, number);
    der::parseUnsigned(element, bytes);
    der::parseOID(element, text);
    der::parseTime(element, number);
    der::parseString(element, text);

    if ((element.tag & der::Constructed) && depth < 16)
      walkDER(element.content, element.size, depth + 1);
  }
}

FUZZ_UNUSED void fuzzDer(const util::Bytes &data) {
  walkDER(data.data(), data.size(), 0);
  util::Bytes converted;

  if (der::convertBER(data, converted))
    walkDER(converted.data(), converted.size(), 0);
}

FUZZ_UNUSED void fuzzX509(const util::Bytes &data) {
  const std::string text(data.begin(), data.end());
  std::string error;
  std::vector<std::pair<std::string, util::Bytes>> blocks;

  if (x509::parsePEM(text, blocks, error)) {
    for (const auto &block : blocks) {
      x509::Certificate certificate;
      x509::PrivateKey key;
      x509::parseCertificate(block.second, certificate, error);
      x509::parsePrivateKey(block.second, key, error);
    }
  }

  x509::Certificate certificate;
  x509::PrivateKey key;

  if (x509::parseCertificate(data, certificate, error)) {
    x509::isSignedBy(certificate, certificate, error);
    x509::matches(key, certificate);
    x509::getFingerprint(certificate);
  }

  if (x509::parsePrivateKey(data, key, error))
    x509::matches(key, certificate);

  x509::KeyFile contents;

  if (x509::readKeyFile(data, "", contents, error) == x509::PKCS12_OK)
    x509::buildIdentities(contents);
}

FUZZ_UNUSED void fuzzPkcs12(const util::Bytes &data) {
  std::string error;
  std::vector<util::Bytes> keys, certificates;
  x509::readPKCS12(data, "", keys, certificates, error);
  x509::readPKCS12(data, "fuzz", keys, certificates, error);
}

FUZZ_UNUSED void fuzzCms(const util::Bytes &data) {
  std::string error;
  cms::SignedData signedData;
  util::Bytes converted;
  const util::Bytes content(20, 0x11);
  cms::parse(data, signedData, error);
  cms::verify(data, content, signedData, error);
  cms::verifyDirect(data, content, signedData, error);

  if (der::convertBER(data, converted))
    cms::parse(converted, signedData, error);

  int64_t status;
  util::Bytes token;
  cms::parseTimestampResponse(data, status, token);
  cms::TimestampToken result;
  cms::verifyTimestampToken(data, content, util::Bytes(), result, error);
  cms::verifyTimestampToken(token, content, util::Bytes(1, 7), result, error);
}

FUZZ_UNUSED void fuzzRequirements(const util::Bytes &data) {
  const std::string text(data.begin(), data.end());
  std::string error;
  util::Bytes blob;
  std::string decompiled;

  if (requirements::compile(text, blob, error))
    requirements::decompile(blob, decompiled, error);

  // The input as a compiled requirement, as a set, and as a blob of a
  // signature.
  std::vector<blob::Entry> entries;
  requirements::parseSet(data, entries, error);
  requirements::decompile(data, decompiled, error);

  plist::Value info, entitlements;
  plist::parse("<plist><dict><key>a</key><string>b</string></dict></plist>",
               info);
  plist::parse("<plist><dict><key>a</key><true/></dict></plist>",
               entitlements);
  requirements::Context context;
  context.identifier = "com.example.fuzz";
  context.cdHash = util::Bytes(20, 0x33);
  context.infoPlist = &info;
  context.entitlements = &entitlements;
  requirements::Certificate certificate;
  certificate.der = util::Bytes(8, 0x44);
  certificate.subject["CN"] = "fuzz";
  certificate.subject["OU"] = "ABCDE12345";
  certificate.extensions.insert("1.2.840.113635.100.6.1.13");
  context.certificates.push_back(certificate);
  context.certificates.push_back(certificate);
  bool satisfied;
  requirements::evaluate(data, context, satisfied, error);

  if (!blob.empty())
    requirements::evaluate(blob, context, satisfied, error);
}

FUZZ_UNUSED void fuzzRegex(const util::Bytes &data) {
  // The pattern, a line feed and the text to search.
  const std::string text(data.begin(), data.end());
  const size_t split = text.find('\n');
  util::Regex regex;

  if (regex.compile(text.substr(0, split)) && split != std::string::npos)
    regex.search(text.substr(split + 1));
}

// Counts the bytes of the body and stops at a size.
class LimitedSink : public http::BodySink {
public:
  bool write(const char *, size_t size, std::string &error) override {
    count += size;
    error = "full";
    return count < 5000;
  }

  size_t count = 0;
};

// The outcome of a response that arrives in parts of 'step' bytes.
std::string parseResponse(const std::string &text, size_t step,
                          bool tunnel) {
  http::Response response;
  http::ResponseParser parser(response, 10000);
  std::string error;

  if (tunnel)
    parser.setTunnel();

  for (size_t i = 0; i < text.size(); i += step) {
    if (!parser.add(text.data() + i, std::min(step, text.size() - i), error))
      return error;
  }

  if (!parser.finish(error))
    return error;

  return std::to_string(response.status) + response.contentType + "\n" +
         std::string(response.body.begin(), response.body.end());
}

FUZZ_UNUSED void fuzzHttp(const util::Bytes &data) {
  const std::string text(data.begin(), data.end());
  http::URL url;
  http::parseURL(text, url);

  // The parts in which a response arrives do not matter.
  for (bool tunnel : {false, true}) {
    const std::string whole =
        parseResponse(text, text.size() + 1, tunnel);

    if (parseResponse(text, 1, tunnel) != whole ||
        parseResponse(text, 13, tunnel) != whole)
      abort();
  }

  LimitedSink sink;
  http::Response response;
  http::ResponseParser parser(response, UINT64_MAX, &sink);
  std::string error;
  parser.add(text.data(), text.size(), error);
}

FUZZ_UNUSED void fuzzBlob(const util::Bytes &data) {
  std::string error;
  std::vector<blob::Entry> entries;

  for (const blob::Profile *profile :
       {&blob::SuperBlobProfile, &blob::RequirementSetProfile}) {
    for (uint32_t magic : {blob::MagicEmbeddedSignature,
                           blob::MagicDetachedSignature,
                           blob::MagicRequirements}) {
      if (blob::parseSuperBlob(data.data(), data.size(), magic, *profile,
                               entries, error)) {
        for (const blob::Entry &entry : entries)
          blob::getMagic(entry.payload);
      }
    }
  }
}

// The input is read as each of the formats of the signature: an embedded or
// detached signature, a CodeDirectory, DER entitlements, the text of
// entitlements and a constraint as a property list.
FUZZ_UNUSED void fuzzSignature(const util::Bytes &data) {
  const std::string text(data.begin(), data.end());
  std::string error;
  signature::EmbeddedSignature embedded;

  if (signature::parseEmbeddedSignature(data.data(), data.size(), embedded,
                                        error)) {
    if (const blob::Entry *set =
            blob::find(embedded.blobs, signature::SlotRequirements)) {
      std::string decompiled;
      requirements::decompile(set->payload, decompiled, error);
    }

    embedded.getCMS();
    embedded.isLinkerSigned();
  }

  signature::DetachedSignature detached;

  if (signature::parseDetachedSignature(data, detached, error)) {
    for (const auto &entry : detached.signatures)
      detached.read(entry.first, embedded, error);
  }

  signature::CodeDirectory directory;

  if (signature::parseCodeDirectory(data, directory, error)) {
    directory.encode();
    directory.getSpecialSlot(1);
    directory.getPageSize();
    signature::getCDHash(data, directory.hashType);
  }

  util::Bytes encoded;
  plist::Value value;

  if (signature::encodeEntitlements(text, encoded, error))
    signature::decodeEntitlements(encoded, value, error);

  signature::decodeEntitlements(data, value, error);

  if (plist::parse(text, value)) {
    signature::validateConstraint(value, false, error);
    signature::validateConstraint(value, true, error);
    signature::encodeConstraint(value, encoded, error);
  }
}

// A static library: its members are inside of it and do not overlap.
FUZZ_UNUSED void fuzzAr(const util::Bytes &data) {
  std::vector<macho::ArchiveMember> members;
  std::string error;

  if (!macho::parseArchive(data.data(), data.size(), members, error))
    return;

  size_t end = 0;

  for (const macho::ArchiveMember &member : members) {
    if (member.offset < end || member.offset > data.size() ||
        member.size > data.size() - member.offset)
      abort();

    end = member.offset + member.size;
  }
}

// A thin or universal Mach-O file, and the edits that make room for a
// signature.
FUZZ_UNUSED void fuzzMachO(const util::Bytes &data) {
  macho::Container container;
  std::string error;

  if (!macho::parseContainer(data, container, error))
    return;

  macho::getSliceOrder(container, true);

  for (const macho::Slice &entry : container.slices) {
    const util::Bytes slice(
        data.begin() + static_cast<ptrdiff_t>(entry.offset),
        data.begin() + static_cast<ptrdiff_t>(entry.offset + entry.size));
    macho::Image image;
    signature::EmbeddedSignature embedded;

    if (!macho::parseImage(slice, image, error))
      continue;

    signature::readEmbeddedSignature(slice, image, embedded, error);
    uint32_t offset = 0;
    util::Bytes copy = slice;
    macho::reserveSignature(copy, 4096, offset, error);
    copy = slice;
    macho::removeSignature(copy, error);
  }
}

FUZZ_UNUSED void fuzzOpenStep(const util::Bytes &data) {
  std::string error;
  plist::Value value;
  plist::parseOpenStep(std::string(data.begin(), data.end()), value, error);
}

// The seals of a CodeResources file: paths without empty, "." and ".."
// components, and for each path one of a file digest (SHA-1 or SHA-256), a
// link target or a nested code seal (neither).
FUZZ_UNUSED void checkResourceSeals(const util::Bytes &data) {
  signature::ResourceSeals seals;
  std::string error;

  if (!signature::parseResourceSeals(data, seals, error)) {
    if (!seals.empty() || error.empty())
      __builtin_trap();

    return;
  }

  if (seals.empty())
    __builtin_trap();

  for (const auto &entry : seals) {
    const std::string &path = entry.first;
    const signature::ResourceSeal &seal = entry.second;
    size_t start = 0;

    for (;;) {
      const size_t end = path.find('/', start);
      const std::string part = path.substr(
          start, end == std::string::npos ? end : end - start);

      if (part.empty() || part == "." || part == "..")
        __builtin_trap();

      if (end == std::string::npos)
        break;

      start = end + 1;
    }

    if (path.find('\0') != std::string::npos ||
        (seal.symlink && (!seal.digest.empty() || seal.target.empty() ||
                          seal.target.find('\0') != std::string::npos)) ||
        (!seal.symlink && !seal.target.empty()) ||
        (!seal.digest.empty() && seal.digest.size() != 20 &&
         seal.digest.size() != 32))
      __builtin_trap();
  }
}

FUZZ_UNUSED void fuzzXCStrings(const util::Bytes &data) {
  std::vector<resources::LanguageTables> tables;
  std::vector<std::string> warnings;
  std::string error;
  resources::compileStringCatalog(std::string(data.begin(), data.end()),
                                  tables, warnings, error);
}

FUZZ_UNUSED void fuzzAppIcon(const util::Bytes &data) {
  std::vector<resources::IconImage> images;
  std::string error;

  if (resources::parseIconSet(std::string(data.begin(), data.end()), images,
                              error)) {
    resources::selectAppIcon(images, "AppIcon", "macosx", false, false);
    resources::selectAppIcon(images, "AppIcon", "iphoneos", true, true);
  }
}

// The first byte chooses the type of the set.
FUZZ_UNUSED void fuzzCatalog(const util::Bytes &data) {
  if (data.empty())
    return;

  resources::CatalogSet set;
  set.type = static_cast<resources::CatalogSetType>(data[0] % 4);
  set.name = "a";
  set.path = "a.set";
  std::vector<resources::CatalogProblem> problems;
  resources::parseCatalogSet(std::string(data.begin() + 1, data.end()),
                             "a.xcassets", set, problems);

  // The entries keep the order of the array, the requested files and a valid
  // template intent, and every problem has a position.
  size_t next = 0;

  for (const resources::CatalogEntry &entry : set.entries) {
    if (entry.index < next || entry.filename != entry.requestedFile)
      abort();

    next = entry.index + 1;
  }

  if (!set.templateIntent.empty() && set.templateIntent != "template" &&
      set.templateIntent != "original" && problems.empty())
    abort();

  for (const resources::CatalogProblem &problem : problems) {
    if (problem.location.empty() || problem.message.empty())
      abort();
  }

  if (problems.size() > resources::CatalogLimits().problems + 1)
    abort();
}

FUZZ_UNUSED void fuzzPlist(const util::Bytes &data) {
  checkResourceSeals(data);
  plist::Value value;
  plist::Loaded loaded;
  plist::load(std::string(data.begin(), data.end()), true, loaded);

  if (plist::parse(std::string(data.begin(), data.end()), value)) {
    plist::Value copy;
    plist::parse(plist::writeXML(value), copy);
    plist::parse(plist::writeBinary(value), copy);
  }
}

// A decoded image through the color conversion, the scaling and the
// premultiplication.
FUZZ_UNUSED void useBitmap(const image::Bitmap &bitmap,
                           const image::ColorProfile &profile) {
  image::Bitmap converted = bitmap, scaled;
  image::ColorOutput output;
  bool changed = false;
  std::string error;

  if (!image::convertColors(converted, profile, image::TARGET_SRGB, output,
                            changed, error))
    return;

  image::scaleDown(converted, converted.width / 2 + 1,
                   converted.height / 2 + 1, scaled, error);
  image::toPremultipliedBgra(converted);

  if (image::toColor(converted, error))
    image::toPremultipliedBgra(converted);
}

// A mode byte, then a PNG. Bit 0 of the mode corrects the checksums of the
// chunks, so that changes reach the parsers behind them.
FUZZ_UNUSED void fuzzPng(util::Bytes data) {
  if (data.empty())
    return;

  const bool correct = data[0] & 1;
  data.erase(data.begin());

  for (size_t at = 8; correct && data.size() >= 12 && at <= data.size() - 12;) {
    const size_t length = util::readBE32(data.data() + at);

    if (length > data.size() - at - 12)
      break;

    util::Bytes crc;
    util::appendBE32(crc, compress::crc32(0, data.data() + at + 4, length + 4));
    std::copy(crc.begin(), crc.end(), data.begin() + at + 8 + length);
    at += 12 + length;
  }

  image::PngImage png;
  std::string error;

  if (!image::decodePng(data.data(), data.size(), png, error))
    return;

  image::ColorProfile profile;

  if (png.bitmap.getSampleCount() <= (1u << 18) &&
      image::getPngColorProfile(png.color, png.bitmap.channels == 2, profile,
                                error))
    useBitmap(png.bitmap, profile);

  util::Bytes encoded;
  image::PngImage again;

  if (png.bitmap.getSampleCount() <= (1u << 16) &&
      image::encodePng(png.bitmap, image::PNG_ENCODE_SRGB, encoded, error) &&
      !image::decodePng(encoded.data(), encoded.size(), again, error))
    std::abort();
}

FUZZ_UNUSED void fuzzIcc(const util::Bytes &data) {
  image::ColorProfile profile;
  std::string error;

  if (!image::parseIccProfile(data.data(), data.size(), profile, error))
    return;

  image::Bitmap bitmap;
  bitmap.width = 4;
  bitmap.height = 4;
  bitmap.channels = profile.gray ? 2 : 4;

  for (size_t i = 0; i < bitmap.getSampleCount(); ++i)
    bitmap.samples8.push_back(static_cast<uint8_t>(i * 17));

  useBitmap(bitmap, profile);
}

FUZZ_UNUSED void fuzzJpeg(const util::Bytes &data) {
  image::JpegInfo info;
  std::string error;

  if (image::readJpegInfo(data.data(), data.size(), info, error) &&
      info.trailing > data.size())
    std::abort();
}

} // unnamed namespace

// NOLINTNEXTLINE(readability-identifier-naming)
extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
#if defined(FUZZ_TARGET_XZ)
  fuzzXz(data, size);
#elif defined(FUZZ_TARGET_HFSPLUS)
  fuzzHfsplus(data, size);
#elif defined(FUZZ_TARGET_UDIF)
  fuzzUdif(data, size);
#elif defined(FUZZ_TARGET_ADC)
  fuzzAdc(data, size);
#elif defined(FUZZ_TARGET_LZVN)
  fuzzLzvn(data, size);
#elif defined(FUZZ_TARGET_LZBITMAP)
  fuzzLzbitmap(data, size);
#elif defined(FUZZ_TARGET_XAR)
  fuzzXar(data, size);
#elif defined(FUZZ_TARGET_PBZX)
  fuzzPbzx(data, size);
#elif defined(FUZZ_TARGET_CPIO)
  fuzzCpio(data, size);
#elif defined(FUZZ_TARGET_MACBINARY)
  fuzzMacBinary(data, size);
#elif defined(FUZZ_TARGET_DER)
  fuzzDer(util::Bytes(data, data + size));
#elif defined(FUZZ_TARGET_X509)
  fuzzX509(util::Bytes(data, data + size));
#elif defined(FUZZ_TARGET_PKCS12)
  fuzzPkcs12(util::Bytes(data, data + size));
#elif defined(FUZZ_TARGET_CMS)
  fuzzCms(util::Bytes(data, data + size));
#elif defined(FUZZ_TARGET_REQUIREMENTS)
  fuzzRequirements(util::Bytes(data, data + size));
#elif defined(FUZZ_TARGET_REGEX)
  fuzzRegex(util::Bytes(data, data + size));
#elif defined(FUZZ_TARGET_HTTP)
  fuzzHttp(util::Bytes(data, data + size));
#elif defined(FUZZ_TARGET_BLOB)
  fuzzBlob(util::Bytes(data, data + size));
#elif defined(FUZZ_TARGET_SIGNATURE)
  fuzzSignature(util::Bytes(data, data + size));
#elif defined(FUZZ_TARGET_MACHO)
  fuzzMachO(util::Bytes(data, data + size));
#elif defined(FUZZ_TARGET_AR)
  fuzzAr(util::Bytes(data, data + size));
#elif defined(FUZZ_TARGET_OPENSTEP)
  fuzzOpenStep(util::Bytes(data, data + size));
#elif defined(FUZZ_TARGET_XCSTRINGS)
  fuzzXCStrings(util::Bytes(data, data + size));
#elif defined(FUZZ_TARGET_APPICON)
  fuzzAppIcon(util::Bytes(data, data + size));
#elif defined(FUZZ_TARGET_CATALOG)
  fuzzCatalog(util::Bytes(data, data + size));
#elif defined(FUZZ_TARGET_PNG)
  fuzzPng(util::Bytes(data, data + size));
#elif defined(FUZZ_TARGET_ICC)
  fuzzIcc(util::Bytes(data, data + size));
#elif defined(FUZZ_TARGET_JPEG)
  fuzzJpeg(util::Bytes(data, data + size));
#elif defined(FUZZ_TARGET_PLIST)
  fuzzPlist(util::Bytes(data, data + size));
#else
#error "no fuzz target selected"
#endif
  return 0;
}
