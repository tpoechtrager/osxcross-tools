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


#ifndef OSXCROSS_COMMON_FORMATS_ARCHIVE_XAR_WRITER_H
#define OSXCROSS_COMMON_FORMATS_ARCHIVE_XAR_WRITER_H

// Writes XAR archives, unsigned or signed. The caller builds the table of
// contents and asks for a range of the heap for each <data> and <ea> element
// of it, with a function that writes the bytes. The offsets are final when
// they are given out. The table is finished, and signed, before the first
// byte of the output is written.

#include <cstdint>
#include <functional>
#include <string>
#include <utility>
#include <vector>

#include "common/base/xml/element.h"
#include "common/crypto/cms/cms.h"
#include "common/crypto/x509/x509.h"
#include "common/formats/compress/sink.h"

namespace archive {

// A time as <creation-time> and the times of the files have it, without the
// "Z" that pkgutil appends and productsign and pkgbuild leave out.
std::string formatXarTime(int64_t seconds);

xml::Element makeXarElement(const std::string &name,
                            const std::string &text = std::string());

// What a <data> or <ea> element says of its bytes.
struct XarStored {
  uint64_t length;              // in the heap
  uint64_t size;                // after decoding
  std::string encoding;         // the "style", "application/octet-stream"
  std::string archivedSha1;     // of the bytes in the heap, hexadecimal
  std::string extractedSha1;    // of the decoded bytes
};

// The element <'tag'> (data or ea) for 'stored' at 'offset' of the heap.
xml::Element makeXarData(const std::string &tag, const XarStored &stored,
                         uint64_t offset);

// The <file> element of a file that has 'stored' at 'offset' of the heap.
xml::Element makeXarFile(uint64_t id, const std::string &name,
                         const XarStored &stored, uint64_t offset);

// Packs 'data' as a zlib stream, which XAR calls "x-gzip", and says what a
// <data> element says of it.
bool packXarData(const std::vector<uint8_t> &data,
                 std::vector<uint8_t> &packed, XarStored &stored,
                 std::string &error);

// What a <data> element says of 'data' that is stored as it is.
XarStored describeXarData(const std::vector<uint8_t> &data);

struct XarSignSettings {
  XarSignSettings() : identity(nullptr), signingTime(0), zlibLevel(9) {}

  // The signer: an RSA key and its chain, the leaf first. Its certificates
  // go into <KeyInfo> of both signatures in this order (the CMS signature
  // itself has them in DER order).
  const x509::Identity *identity;
  // Seconds since 1970; <creation-time> and the signing time of the CMS
  // signature.
  int64_t signingTime;
  // Gets the time-stamp token of the CMS signature value (see
  // cms::signPackage()); none if empty. It changes the size of the CMS slot.
  cms::Timestamper timestamper;
  // libdeflate's level for the table of contents.
  int zlibLevel;
};

class XarWriter {
public:
  // Writes the bytes of one range; returns false with a reason in 'error'.
  typedef std::function<bool(compress::Sink &output, std::string &error)>
      Content;

  XarWriter();

  // Signs the archive as productsign does (see xar-sign.h): the checksum is
  // then followed by an RSA and a CMS signature of it at the start of the
  // heap. Call it before the first addData(); the identity of the settings
  // must outlive prepare().
  bool sign(const XarSignSettings &settings, std::string &error);

  // Reserves 'length' bytes of the heap behind the ranges before and returns
  // their offset. write() calls 'content' for them, in this order.
  uint64_t addData(uint64_t length, const Content &content);

  // The same for bytes that are kept in memory.
  uint64_t addData(std::vector<uint8_t> data);

  // Finishes the table: 'root' is <xar> with a <toc> child that holds the
  // elements of the files; <creation-time> 'creationTime', <checksum> and the
  // signature elements are put in front of them. A signed archive is signed
  // here. Fails for a table that is larger than MaxXarTocSize.
  bool prepare(xml::Element root, const std::string &creationTime,
               std::string &error);

  // Writes the header, the table, its checksum and the heap. Call it after
  // prepare(). The output is not complete if it fails.
  bool write(compress::Sink &output, std::string &error) const;

private:
  struct Range {
    uint64_t length;
    Content content;
  };

  bool makeSignatures(const util::Bytes &digest, util::Bytes &signatures,
                      std::string &error) const;

  uint64_t end; // of the heap so far
  bool isSigned;
  XarSignSettings signSettings;
  uint64_t rsaSize;
  std::vector<Range> ranges;
  std::vector<uint8_t> head; // header, table and checksum
};

} // namespace archive

#endif // OSXCROSS_COMMON_FORMATS_ARCHIVE_XAR_WRITER_H
