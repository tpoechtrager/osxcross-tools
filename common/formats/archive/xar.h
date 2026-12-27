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

#ifndef OSXCROSS_COMMON_FORMATS_ARCHIVE_XAR_H
#define OSXCROSS_COMMON_FORMATS_ARCHIVE_XAR_H

// A reader for XAR archives, the container of an Xcode .xip (which has the
// files Content and Metadata). It reads the header and the table of
// contents; the data of the files stays where it is and is read through the
// Source, a range at a time.
//
// The layout: a header of 28 bytes (all numbers big-endian), the table of
// contents (XML, compressed with zlib), and the heap, which holds the data of
// the files at offsets given in the table. Bytes after the heap are ignored
// (Xcode 8 has some).

#include <cstdint>
#include <string>
#include <vector>

#include "common/base/xml/element.h"
#include "common/formats/archive/source.h"
#include "common/formats/compress/sink.h"

namespace archive {

// The limits of the table of contents that XarReader accepts, for those who
// write archives: the levels of <file> elements (a file in the top directory
// has one), the bytes of the table before compression, and the sum of the
// lengths of all paths. A small table can stand for many gigabytes of paths,
// as the names of the directories are repeated in each path below them.
// The depth is that of Apple's pkgutil on macOS 26, which expands 253 levels
// and fails for 254 (libxml2 reads 256 nested elements). Reading, copying and
// writing the tree of the table are recursive, so a higher value costs stack.
const unsigned MaxXarDepth = 253;
const uint64_t MaxXarTocSize = 64u << 20;
const uint64_t MaxXarPathBytes = 256u << 20;

// A number of the table of contents: decimal digits, at most INT64_MAX, so
// that the sums of offsets cannot overflow.
bool parseNumber(const std::string &text, uint64_t &value);

struct XarFile {
  enum Encoding {
    STORED,  // application/octet-stream, or no encoding given
    ZLIB,    // application/x-gzip (a zlib stream, as in all XAR writers)
    BZIP2,   // application/x-bzip2
    XZ,      // application/x-xz
    LZMA,    // application/x-lzma
    UNKNOWN_ENCODING
  };

  XarFile()
      : hasMode(false), mode(0), hasUid(false), uid(0), hasGid(false), gid(0),
        hasMtime(false), mtime(0), hasData(false), encoding(STORED),
        offset(0), length(0), size(0) {}

  std::string id;
  std::string name; // decoded, as the table has it
  // The names of the directories and of the file, joined with '/'.
  std::string path;
  std::string type; // "file", "directory", "symlink", "hardlink", ...
  // The "link" attribute of <type>: "original" for the entry of a hard link
  // that holds the data, else the id of the entry that does; empty if the
  // attribute is missing.
  std::string typeLink;
  // The text of <link> (the target of a symbolic link) and its "type"
  // attribute ("file", "directory", "broken", ...).
  std::string linkTarget;
  std::string linkType;
  // The permissions (<mode>, octal), the owner and the group (numbers and
  // names) and the modification time (<mtime>, in seconds since 1970 UTC).
  // The flags tell whether the table has the field with a valid value.
  bool hasMode;
  uint32_t mode;
  bool hasUid;
  uint32_t uid;
  bool hasGid;
  uint32_t gid;
  std::string user;
  std::string group;
  bool hasMtime;
  int64_t mtime;
  bool hasData;
  Encoding encoding;
  std::string encodingStyle; // the text of the style attribute
  uint64_t offset;           // in the heap
  uint64_t length;           // the bytes in the archive
  uint64_t size;             // the bytes after decoding
  // The checksums of the TOC; "sha1" (the style in lower case) and the
  // hexadecimal digest, or empty.
  std::string archivedChecksumStyle;
  std::string archivedChecksum;
  std::string extractedChecksumStyle;
  std::string extractedChecksum;
};

// An extended attribute of an entry (an <ea> element).
struct XarAttribute {
  std::string name;
  // Where the value is, for readData() and readMember(); the path is that of
  // the entry. hasData is false if the element lacks the name or a number.
  XarFile data;
};

// A <signature> or <x-signature> element of the table: where its bytes are
// in the heap, and the certificates of its <KeyInfo> (DER, in the order of
// the table; Apple puts the signer first). Nothing of it is checked.
struct XarSignature {
  XarSignature() : extended(false), offset(0), size(0), valid(false) {}

  bool extended; // <x-signature>
  std::string style; // "RSA", "CMS"
  uint64_t offset;
  uint64_t size;
  std::vector<std::vector<uint8_t>> certificates;
  // False if <offset> or <size> is missing or not a number, or a
  // certificate is not valid base64.
  bool valid;
};

class XarReader {
public:
  XarReader()
      : source(nullptr), heap(0), tocStored(0), tocDecoded(0),
        checksumAlgorithm(0), keepTable(false) {}

  // Call before open() to keep the parsed table of contents, for a caller
  // that writes the archive again (getTable()). Ordinary readers do not
  // keep it.
  void setKeepTable(bool keep) { keepTable = keep; }

  // Reads the header and the table of contents. The source must stay valid
  // as long as the reader is used. Fails if the header is wrong, if the
  // checksum of the table (SHA-1 or SHA-256 of the compressed table, stored
  // in the heap) does not match, if the table is larger than 64 MiB when
  // decoded, if it cannot be decoded or is not a
  // XAR table, or if a number in it is not a number.
  bool open(const Source &source, std::string &error);

  // All entries of the table in document order, directories before what is
  // in them.
  const std::vector<XarFile> &files() const { return entries; }

  // The extended attributes of an entry of files().
  const std::vector<XarAttribute> &attributes(const XarFile &file) const {
    return attributeList[static_cast<size_t>(&file - entries.data())];
  }

  // The entry with this path ("Content", "dir/file"), or null.
  const XarFile *find(const std::string &path) const;

  // Where the data of a file is in the source: the offset of the first byte
  // and the number of bytes (the archived length). Fails if the file has no
  // data or if the range is not inside the source, which a table that is cut
  // off or wrong gives.
  bool dataRange(const XarFile &file, uint64_t &offset, uint64_t &length,
                 std::string &error) const;

  // Writes the content of a file to 'sink': the stored bytes, or the bytes
  // after decoding the encoding of the file (zlib, bzip2, xz or lzma, as the
  // table names it), in pieces and with a memory that does not depend on the
  // size. Fails if the file has no data, if its range is not inside the
  // source (see dataRange()), if the encoding is UNKNOWN_ENCODING or the
  // data cannot be decoded, if the content has more or fewer bytes than the
  // <size> of the table (a larger content is detected as soon as it exceeds
  // it, so that a small member cannot decode to gigabytes), or if the sink
  // fails. Checksums are not checked here. Data that was written before an
  // error is not taken back.
  bool readData(const XarFile &file, compress::Sink &sink,
                std::string &error) const;

  uint64_t heapOffset() const { return heap; }

  // The source of open(); only valid after it succeeded.
  const Source &getSource() const { return *source; }

  // The size of the table in the archive and after decoding.
  uint64_t tocStoredSize() const { return tocStored; }
  uint64_t tocDecodedSize() const { return tocDecoded; }

  // The "style" of every <signature> and <x-signature> element of the table
  // ("RSA", "CMS"); empty if the archive is not signed. The signatures are
  // not checked.
  const std::vector<std::string> &signatureStyles() const {
    return signatures;
  }

  // The signatures in the order of the table.
  const std::vector<XarSignature> &signatureElements() const {
    return signatureList;
  }

  // The digest of the compressed table as stored in the heap, which open()
  // compared with the table (SHA-1 or SHA-256); empty if the table names no
  // checksum of these kinds. The signatures sign these bytes.
  const std::vector<uint8_t> &tocDigest() const { return digest; }

  // The "style" of the table's own checksum ("sha1") and the number in the
  // header (0 none, 1 SHA-1, 2 MD5, 3 another one named in the header).
  const std::string &tocChecksumStyle() const { return checksumStyle; }
  uint32_t headerChecksumAlgorithm() const { return checksumAlgorithm; }

  // The root element (<xar>) of the table as parsed, if setKeepTable(true)
  // was called before open(); empty otherwise. It has what XarFile leaves
  // out (unknown elements, attributes, extended attributes), but not
  // comments, processing instructions and the position of text between
  // elements.
  const xml::Element &getTable() const { return tableRoot; }

private:
  const Source *source;
  uint64_t heap;
  uint64_t tocStored;
  uint64_t tocDecoded;
  uint32_t checksumAlgorithm;
  std::string checksumStyle;
  std::vector<std::string> signatures;
  std::vector<XarSignature> signatureList;
  std::vector<uint8_t> digest;
  std::vector<XarFile> entries;
  std::vector<std::vector<XarAttribute> > attributeList; // as 'entries'
  bool keepTable;
  xml::Element tableRoot;
};

} // namespace archive

#endif // OSXCROSS_COMMON_FORMATS_ARCHIVE_XAR_H
