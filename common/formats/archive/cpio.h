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

#ifndef OSXCROSS_COMMON_FORMATS_ARCHIVE_CPIO_H
#define OSXCROSS_COMMON_FORMATS_ARCHIVE_CPIO_H

// A reader for cpio archives that is fed with the bytes of the archive as
// they come, in pieces of any size: a piece may end inside a header, a name
// or the data of an entry. It never holds more than one header and one name.
//
// The formats are the portable ASCII format ("odc", magic 070707, which all
// Xcode .xip files use) and the "new" ASCII format (070701, and 070702 with
// a checksum that is not verified). Every field of a header must be what the
// format allows, the name must end with one NUL and have no other. Hard
// links are reported as they are stored: odc has the data with every link,
// newc with the last one only.
//
// Positions are those of the stream, so that a reader can start in the
// middle of an archive, at the position of a header that is known, and so
// that entries can be found again later.

#include <cstddef>
#include <cstdint>
#include <string>

namespace archive {

struct CpioEntry {
  CpioEntry()
      : dev(0), ino(0), mode(0), uid(0), gid(0), nlink(0), rdev(0), mtime(0),
        size(0), headerOffset(0), dataOffset(0), linkWithoutData(false) {}

  // Clears all fields, but keeps the memory of the name for the next entry.
  void reset() {
    name.clear();
    dev = ino = rdev = mtime = size = headerOffset = dataOffset = 0;
    mode = uid = gid = nlink = 0;
    linkWithoutData = false;
  }

  std::string name;
  uint64_t dev;
  uint64_t ino;
  uint32_t mode; // the type in the bits of 0170000
  uint32_t uid;
  uint32_t gid;
  uint32_t nlink;
  uint64_t rdev;
  uint64_t mtime;
  uint64_t size;         // the bytes of data
  uint64_t headerOffset; // of the header in the stream
  uint64_t dataOffset;   // of the first byte of data
  // For records of an Apple Archive (no cpio entry has it): a hard link
  // whose data is in another record.
  bool linkWithoutData;

  bool isDirectory() const { return (mode & 0170000) == 0040000; }
  bool isRegular() const { return (mode & 0170000) == 0100000; }
  bool isSymlink() const { return (mode & 0170000) == 0120000; }
};

// What the reader tells about the archive. The functions are called from
// feed(), in the order of the archive.
class CpioHandler {
public:
  enum Action {
    READ_DATA, // deliver the data of the entry through data()
    SKIP_DATA, // do not deliver it (and do not copy it)
    STOP       // end the reading; feed() returns true and ignores the rest
  };

  virtual ~CpioHandler() {}

  // A header and the name were read; not called for the trailer.
  virtual Action entry(const CpioEntry &entry) = 0;

  // The data of an entry for which entry() returned READ_DATA, in pieces
  // that add up to entry.size (it is not called for an entry without data).
  // Returning false ends the reading with an error.
  virtual bool data(const CpioEntry &entry, const uint8_t *data,
                    size_t size) {
    (void)entry;
    (void)data;
    (void)size;
    return true;
  }

  // The entry is complete (called after the data, if there is any).
  virtual bool entryEnd(const CpioEntry &entry) {
    (void)entry;
    return true;
  }
};

class CpioReader {
public:
  explicit CpioReader(CpioHandler &handler);

  // Starts (again) at 'offset' of the stream, which must be the position of
  // a header: the next byte that is fed is the first byte of it. Entries in
  // the new format start at multiples of 4.
  void start(uint64_t offset = 0);

  // Reads the next bytes of the stream. Fails, with the reason and the offset
  // in 'error', if the archive is not valid or the handler fails. After the
  // trailer or STOP, it only counts the bytes.
  bool feed(const uint8_t *data, size_t size, std::string &error);

  // The trailer was read.
  bool finished() const { return state == FINISHED; }

  // The handler asked to stop.
  bool stopped() const { return state == STOPPED; }

  // The position of the next byte that is expected.
  uint64_t offset() const { return position; }

  // True between two entries: the bytes so far end with an entry and the next
  // one has not started. The place where a stream may end or be cut.
  bool atEntryBoundary() const { return state == HEADER && headerFill == 0; }

private:
  enum State {
    HEADER,
    NAME,
    NAME_PADDING, // the new format aligns the data to 4 bytes
    DATA,
    DATA_PADDING, // and the next header
    FINISHED,
    STOPPED,
    FAILED
  };
  enum Format { ODC, NEWC };

  static const size_t OdcHeaderSize = 76;
  static const size_t NewcHeaderSize = 110;
  static const size_t MaxNameSize = 4096;

  bool fail(const std::string &text, std::string &error);
  bool checkMagic(const uint8_t *magic, std::string &error);
  bool parseHeader(const uint8_t *fields, std::string &error);
  bool finishName(std::string &error);

  CpioHandler &handler;
  State state;
  Format format;
  uint64_t position;
  CpioEntry current;
  bool readData;
  uint8_t header[NewcHeaderSize];
  size_t headerFill;
  size_t headerSize;
  size_t nameSize;
  std::string name;
  uint64_t dataLeft;
  size_t paddingLeft;
};

} // namespace archive

#endif // OSXCROSS_COMMON_FORMATS_ARCHIVE_CPIO_H
