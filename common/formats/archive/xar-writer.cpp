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
#include "common/base/xml/writer.h"
#include "common/crypto/crypto.h"
#include "common/formats/archive/xar.h"
#include "common/formats/compress/zlib.h"

namespace archive {

namespace {

const uint64_t ChecksumSize = 20;
const uint16_t HeaderSize = 28;
const uint32_t HeaderSha1 = 1;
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

XarWriter::XarWriter() : end(ChecksumSize) {}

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

  xml::Element checksum = makeXarElement("checksum");
  checksum.attributes.push_back({"style", "sha1"});
  checksum.children.push_back(makeXarElement("offset", "0"));
  checksum.children.push_back(
      makeXarElement("size", std::to_string(ChecksumSize)));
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

  if (!compress::encodeZlib(TocLevel,
                            reinterpret_cast<const uint8_t *>(text.data()),
                            text.size(), compressed, error))
    return false;

  head.assign({'x', 'a', 'r', '!'});
  putBE(head, HeaderSize, 2);
  putBE(head, 1, 2);
  putBE(head, compressed.size(), 8);
  putBE(head, text.size(), 8);
  putBE(head, HeaderSha1, 4);
  head.insert(head.end(), compressed.begin(), compressed.end());
  const std::vector<uint8_t> digest = crypto::hash(crypto::SHA1, compressed);
  head.insert(head.end(), digest.begin(), digest.end());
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
