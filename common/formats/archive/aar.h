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

#ifndef OSXCROSS_COMMON_FORMATS_ARCHIVE_AAR_H
#define OSXCROSS_COMMON_FORMATS_ARCHIVE_AAR_H

// A reader for Apple Archive streams (the payload of an .aea file, see
// aea.h) that is fed with the bytes as they come, in pieces of any size: a
// piece may end inside a record or inside the data of an entry. It never
// holds more than one record (at most 64 KiB).
//
// A record is "AA01", a u16 length (little-endian, of the whole record) and
// fields. A field is a key of four characters and a value that the last
// character of the key sizes:
//
//   1 2 4 8  an unsigned integer of that many bytes
//   F G H I J  a checksum or hash of 4, 20, 32, 48 or 64 bytes
//   P        a u16 length and that many bytes (a string, no NUL)
//   S        a time: i64 seconds
//   T        a time: i64 seconds, u32 nanoseconds
//   A B C    a blob of up to 2^16, 2^32 or 2^64 bytes: the field holds the
//            size, the bytes follow the record
//
// The reader uses TYP1 (the type, 'F', 'D' or 'L'), PATP, LNKP, UID, GID,
// MOD (with the type bits), MTMS or MTMT, HLC (the hard link cluster) and the
// blob DAT, which is the data of a file. Other keys are skipped if their type
// is one of the above, other blobs with their bytes; every other type fails,
// because the size of the value is not known. The stream has no trailer: it
// ends after the last record or blob.
//
// "aa archive" of macOS 26 writes MTMS for a time without nanoseconds, the
// blobs XAT and ACL after DAT, and with more fields the hashes above. It
// stores the data with every hard link. "aa convert" of a newc cpio archive
// writes links without DAT.
// Records with the same HLC are hard links of one file. A link may have no
// DAT field and then has the data of another record of its cluster, which
// the reader leaves to the user. The Xcode files have no HLC and hold every
// link as a file with its data. A stream that "aa archive -d <dir>" writes
// starts with the directory itself, a record of type D with an empty path;
// the reader reports it as an entry with an empty path (no other type may
// have one).
//
// Positions are those of the stream, so that a reader can start in the
// middle of a stream, at the position of a record that is known, and so that
// entries can be found again later.
//
// Xcode_27.3.aea has only TYP1, PATP, LNKP, UID1, GID1, MOD2, FLG1, AFT1,
// DATA and DATB. The type C and the key DATC have not been seen in any
// archive; they are written from what is known of the format, so the tests
// with them only show that the reader and the writer in tests/scripts agree.

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace archive {

struct AarEntry {
  AarEntry()
      : type(0), mode(0), uid(0), gid(0), size(0), hasData(false),
        hasHardLinkCluster(false), hardLinkCluster(0), hasMtime(false),
        mtimeSeconds(0), mtimeNanoseconds(0), headerOffset(0), dataOffset(0) {
  }

  uint8_t type; // 'F' file, 'D' directory, 'L' symbolic link, others as read
  std::string path;
  std::string link; // the target of a symbolic link
  uint32_t mode;    // as stored: with the type in the bits of 0170000
  uint32_t uid;
  uint32_t gid;
  uint64_t size;    // the bytes of data (0 if there is no blob)
  bool hasData;     // there is a DAT field, also of size 0
  bool hasHardLinkCluster;
  uint64_t hardLinkCluster;
  bool hasMtime;    // the Xcode files have no times
  int64_t mtimeSeconds;
  uint32_t mtimeNanoseconds;
  uint64_t headerOffset; // of the record in the stream
  uint64_t dataOffset;   // of the first byte of data, after the record

  bool isDirectory() const { return type == 'D'; }
  bool isRegular() const { return type == 'F'; }
  bool isSymlink() const { return type == 'L'; }
};

// What the reader tells about the stream. The functions are called from
// feed(), in the order of the stream.
class AarHandler {
public:
  enum Action {
    READ_DATA, // deliver the data of the entry through data()
    SKIP_DATA, // do not deliver it (and do not copy it)
    STOP       // end the reading; feed() returns true and ignores the rest
  };

  virtual ~AarHandler() {}

  // A record was read.
  virtual Action entry(const AarEntry &entry) = 0;

  // The data of an entry for which entry() returned READ_DATA, in pieces
  // that add up to entry.size (it is not called for an entry without data).
  // Returning false ends the reading with an error.
  virtual bool data(const AarEntry &entry, const uint8_t *data, size_t size) {
    (void)entry;
    (void)data;
    (void)size;
    return true;
  }

  // The entry is complete (called after the data, if there is any).
  virtual bool entryEnd(const AarEntry &entry) {
    (void)entry;
    return true;
  }
};

class AarReader {
public:
  explicit AarReader(AarHandler &handler);

  // Starts (again) at 'offset' of the stream, which must be the position of
  // a record: the next byte that is fed is the first byte of it.
  void start(uint64_t offset = 0);

  // Reads the next bytes of the stream. Fails, with the reason and the offset
  // in 'error', if the stream is not valid or the handler fails. After STOP,
  // it only counts the bytes.
  bool feed(const uint8_t *data, size_t size, std::string &error);

  // Tells that the stream is complete. Fails if it ends inside a record or
  // inside the data of an entry.
  bool finish(std::string &error);

  // The handler asked to stop.
  bool stopped() const { return state == STOPPED; }

  // The position of the next byte that is expected.
  uint64_t offset() const { return position; }

  // True between two entries: the bytes so far end with an entry and the next
  // one has not started. The place where a stream may end or be cut.
  bool atEntryBoundary() const { return state == HEADER && recordFill == 0; }

private:
  enum State { HEADER, SKIP_BEFORE, DATA, SKIP_AFTER, STOPPED, FAILED };

  static const size_t PrefixSize = 6;

  bool fail(const std::string &text, std::string &error);
  bool handlerFailed(std::string &error);
  bool checkPrefix(const uint8_t *prefix, std::string &error);
  bool parseRecord(const uint8_t *record, size_t size, std::string &error);
  bool finishRecord(const uint8_t *record, size_t size, std::string &error);
  bool startData(std::string &error);
  bool endEntry(std::string &error);

  AarHandler &handler;
  State state;
  uint64_t position;
  AarEntry current;
  bool readData;
  std::vector<uint8_t> record;
  size_t recordFill;
  size_t recordSize;
  uint64_t dataLeft;
  uint64_t skipBefore; // blobs in front of DAT that are still to come
  uint64_t skipAfter;  // and those after it
};

} // namespace archive

#endif // OSXCROSS_COMMON_FORMATS_ARCHIVE_AAR_H
