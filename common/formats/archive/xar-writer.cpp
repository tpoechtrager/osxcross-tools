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


#include "common/formats/archive/xar-writer.h"

#include <cstdio>
#include <memory>

#include "common/base/util/civil-time.h"
#include "common/base/util/text.h"
#include "common/base/xml/writer.h"
#include "common/crypto/crypto.h"
#include "common/formats/archive/xar.h"
#include "common/formats/compress/zlib.h"

namespace archive {

namespace {

const uint64_t CmsSlotSize = 6144;
const uint64_t CmsSlotSizeStamped = 9216;
const uint64_t ChecksumSize = 20;
const uint16_t HeaderSize = 28;
const uint32_t HeaderSha1 = 1;
const int MemberZlibLevel = 9;
const int TocLevel = 9;

void putBE(std::vector<uint8_t> &out, uint64_t value, int bytes) {
  for (int shift = (bytes - 1) * 8; shift >= 0; shift -= 8)
    out.push_back(static_cast<uint8_t>(value >> shift));
}

xml::Element *findToc(xml::Element &root) {
  for (xml::Element &child : root.children) {
    if (child.name == "toc")
      return &child;
  }

  return nullptr;
}

// Base64 with a line feed after every 72 characters, as in <X509Certificate>
// of Apple's tables.
std::string wrapBase64(const util::Bytes &der) {
  const std::string text = util::encodeBase64(util::toString(der));
  std::string out;

  for (size_t at = 0; at < text.size(); at += 72) {
    if (at != 0)
      out += '\n';

    out += text.substr(at, 72);
  }

  return out;
}

xml::Element makeSignature(const std::string &name, const std::string &style,
                           uint64_t offset, uint64_t size,
                           const std::vector<x509::Certificate> &chain) {
  xml::Element signature = makeXarElement(name);
  signature.attributes.push_back({"style", style});
  signature.children.push_back(
      makeXarElement("offset", std::to_string(offset)));
  signature.children.push_back(
      makeXarElement("size", std::to_string(size)));
  xml::Element keyInfo = makeXarElement("KeyInfo");
  keyInfo.attributes.push_back({"xmlns", "http://www.w3.org/2000/09/xmldsig#"});
  xml::Element data = makeXarElement("X509Data");

  for (const x509::Certificate &certificate : chain)
    data.children.push_back(
        makeXarElement("X509Certificate", wrapBase64(certificate.der)));

  keyInfo.children.push_back(data);
  signature.children.push_back(keyInfo);
  return signature;
}

uint64_t getCmsSlot(const XarSignSettings &settings) {
  return settings.timestamper ? CmsSlotSizeStamped : CmsSlotSize;
}

// The limits of XarReader for the <file> elements below 'parent', whose path
// has 'prefix' bytes. 'pathBytes' counts the lengths of the paths.
bool checkFiles(const xml::Element &parent, uint64_t prefix, unsigned depth,
                uint64_t &pathBytes, std::string &error) {
  if (depth > MaxXarDepth) {
    error = "the package would have directories nested too deep";
    return false;
  }

  for (const xml::Element &node : parent.children) {
    if (node.name != "file")
      continue;

    const xml::Element *name = node.findChild("name");
    const uint64_t path = prefix + (prefix ? 1 : 0) +
                          (name ? name->text.size() : 0);
    pathBytes += path;

    if (pathBytes > MaxXarPathBytes) {
      error = "the paths of the members of the package would be too long";
      return false;
    }

    if (!checkFiles(node, path, depth + 1, pathBytes, error))
      return false;
  }

  return true;
}

// Counts what goes through, so that a range with more or less bytes than were
// reserved is an error.
class CountingSink : public compress::Sink {
public:
  explicit CountingSink(compress::Sink &output) : count(0), output(output) {}

  bool write(const uint8_t *data, size_t size) override {
    count += size;
    return output.write(data, size);
  }

  uint64_t count;

private:
  compress::Sink &output;
};

} // unnamed namespace

std::string formatXarTime(int64_t seconds) {
  const util::CivilTime time = util::toCivilTime(seconds);
  char buffer[64];
  snprintf(buffer, sizeof(buffer), "%04lld-%02d-%02dT%02d:%02d:%02d",
           static_cast<long long>(time.year), time.month, time.day,
           time.hour, time.minute, time.second);
  return buffer;
}

xml::Element makeXarElement(const std::string &name, const std::string &text) {
  xml::Element element;
  element.name = name;
  element.text = text;
  return element;
}

xml::Element makeXarData(const std::string &tag, const XarStored &stored,
                         uint64_t offset) {
  xml::Element data = makeXarElement(tag);
  data.children.push_back(
      makeXarElement("length", std::to_string(stored.length)));
  data.children.push_back(makeXarElement("offset", std::to_string(offset)));
  data.children.push_back(makeXarElement("size", std::to_string(stored.size)));
  xml::Element encoding = makeXarElement("encoding");
  encoding.attributes.push_back({"style", stored.encoding});
  data.children.push_back(encoding);

  for (const char *name : {"extracted-checksum", "archived-checksum"}) {
    xml::Element checksum = makeXarElement(
        name, name[0] == 'e' ? stored.extractedSha1 : stored.archivedSha1);
    checksum.attributes.push_back({"style", "sha1"});
    data.children.push_back(checksum);
  }

  return data;
}

xml::Element makeXarFile(uint64_t id, const std::string &name,
                         const XarStored &stored, uint64_t offset) {
  xml::Element file = makeXarElement("file");
  file.attributes.push_back({"id", std::to_string(id)});
  file.children.push_back(makeXarData("data", stored, offset));
  file.children.push_back(makeXarElement("type", "file"));
  file.children.push_back(makeXarElement("name", name));
  return file;
}

bool packXarData(const std::vector<uint8_t> &data,
                 std::vector<uint8_t> &packed, XarStored &stored,
                 std::string &error) {
  packed.clear();

  if (!compress::encodeZlib(MemberZlibLevel, data.data(), data.size(), packed,
                            error))
    return false;

  stored = {packed.size(), data.size(), "application/x-gzip",
            util::toHex(crypto::hash(crypto::SHA1, packed)),
            util::toHex(crypto::hash(crypto::SHA1, data))};
  return true;
}

XarStored describeXarData(const std::vector<uint8_t> &data) {
  const std::string sha1 = util::toHex(crypto::hash(crypto::SHA1, data));
  return {data.size(), data.size(), "application/octet-stream", sha1, sha1};
}

XarWriter::XarWriter() : end(ChecksumSize), isSigned(false), rsaSize(0) {}

bool XarWriter::sign(const XarSignSettings &settings, std::string &error) {
  if (settings.identity == nullptr || settings.identity->chain.empty()) {
    error = "no signing identity";
    return false;
  }

  if (settings.identity->key.type != x509::RSA_KEY) {
    error = "package signatures need an RSA key";
    return false;
  }

  if (!ranges.empty()) {
    error = "the archive is signed too late";
    return false;
  }

  const util::Bytes &modulus = settings.identity->key.rsa.modulus;
  size_t lead = 0;

  while (lead < modulus.size() && modulus[lead] == 0)
    ++lead;

  isSigned = true;
  signSettings = settings;
  rsaSize = modulus.size() - lead;
  end = ChecksumSize + rsaSize + getCmsSlot(settings);
  return true;
}

uint64_t XarWriter::addData(uint64_t length, const Content &content) {
  const uint64_t offset = end;
  end += length;
  ranges.push_back(Range{length, content});
  return offset;
}

uint64_t XarWriter::addData(std::vector<uint8_t> data) {
  const std::shared_ptr<std::vector<uint8_t> > bytes =
      std::make_shared<std::vector<uint8_t> >(std::move(data));
  return addData(bytes->size(),
                 [bytes](compress::Sink &output, std::string &error) {
                   if (output.write(bytes->data(), bytes->size()))
                     return true;

                   error = "cannot write the output";
                   return false;
                 });
}

bool XarWriter::prepare(xml::Element root, const std::string &creationTime,
                        std::string &error) {
  xml::Element *toc = findToc(root);

  if (toc == nullptr) {
    error = "the table of contents has no <toc>";
    return false;
  }

  uint64_t pathBytes = 0;

  if (!checkFiles(*toc, 0, 0, pathBytes, error))
    return false;

  xml::Element checksum = makeXarElement("checksum");
  checksum.attributes.push_back({"style", "sha1"});
  checksum.children.push_back(makeXarElement("offset", "0"));
  checksum.children.push_back(
      makeXarElement("size", std::to_string(ChecksumSize)));
  if (isSigned) {
    const std::vector<x509::Certificate> &chain = signSettings.identity->chain;
    toc->children.insert(
        toc->children.begin(),
        makeSignature("x-signature", "CMS", ChecksumSize + rsaSize,
                      getCmsSlot(signSettings), chain));
    toc->children.insert(
        toc->children.begin(),
        makeSignature("signature", "RSA", ChecksumSize, rsaSize, chain));
  }

  toc->children.insert(toc->children.begin(), std::move(checksum));
  toc->children.insert(toc->children.begin(),
                       makeXarElement("creation-time", creationTime));
  std::string text;

  if (!xml::write(root, xml::WriteSettings(), text, error)) {
    error = "cannot write the table of contents: " + error;
    return false;
  }

  if (text.size() > MaxXarTocSize) {
    error = "the table of contents of the package would have " +
            std::to_string(text.size()) + " bytes, more than the " +
            std::to_string(MaxXarTocSize) + " that can be read";
    return false;
  }

  std::vector<uint8_t> compressed;

  if (!compress::encodeZlib(isSigned ? signSettings.zlibLevel : TocLevel,
                            reinterpret_cast<const uint8_t *>(text.data()),
                            text.size(), compressed, error))
    return false;

  const util::Bytes digest = crypto::hash(crypto::SHA1, compressed);
  util::Bytes signatures;

  if (isSigned && !makeSignatures(digest, signatures, error))
    return false;

  head.assign({'x', 'a', 'r', '!'});
  putBE(head, HeaderSize, 2);
  putBE(head, 1, 2);
  putBE(head, compressed.size(), 8);
  putBE(head, text.size(), 8);
  putBE(head, HeaderSha1, 4);
  head.insert(head.end(), compressed.begin(), compressed.end());
  head.insert(head.end(), digest.begin(), digest.end());
  head.insert(head.end(), signatures.begin(), signatures.end());
  return true;
}

// The RSA signature and the CMS signature in its slot.
bool XarWriter::makeSignatures(const util::Bytes &digest,
                               util::Bytes &signatures,
                               std::string &error) const {
  const x509::Identity &identity = *signSettings.identity;

  if (!crypto::getBackend().signRSA(identity.key.rsa, crypto::SHA1,
                                    digest.data(), digest.size(), signatures,
                                    error))
    return false;

  if (signatures.size() != rsaSize) {
    error = "the RSA signature has an unexpected size";
    return false;
  }

  const uint64_t cmsSlot = getCmsSlot(signSettings);
  util::Bytes cms;

  if (!cms::signPackage(identity, digest, signSettings.signingTime, cms, error,
                        signSettings.timestamper))
    return false;

  if (cms.size() > cmsSlot) {
    error = "the CMS signature (" + std::to_string(cms.size()) +
            " bytes) does not fit into its slot of " +
            std::to_string(cmsSlot) + " bytes";
    return false;
  }

  cms.resize(static_cast<size_t>(cmsSlot), 0);
  signatures.insert(signatures.end(), cms.begin(), cms.end());
  return true;
}

bool XarWriter::write(compress::Sink &output, std::string &error) const {
  if (head.empty()) {
    error = "the table of contents is not finished";
    return false;
  }

  if (!output.write(head.data(), head.size())) {
    error = "cannot write the output";
    return false;
  }

  for (const Range &range : ranges) {
    CountingSink counted(output);

    if (!range.content(counted, error))
      return false;

    if (counted.count != range.length) {
      error = "a member does not have the announced size";
      return false;
    }
  }

  return true;
}

} // namespace archive
