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

#ifndef OSXCROSS_COMMON_FORMATS_ARCHIVE_TAR_H
#define OSXCROSS_COMMON_FORMATS_ARCHIVE_TAR_H

// A writer for tar archives in the POSIX ustar format. What does not fit
// into a ustar header goes into a pax extended header in front of the entry
// (a record "path", "linkpath", "size", "uid", "gid", "uname", "gname" or
// "mtime"): paths that do not split into the 155 + 100 bytes of the prefix
// and the name, link targets of more than 100 bytes, sizes of 8 GiB and
// more, numbers that do not fit into 7 or 11 octal digits (also negative
// times) and names of more than 31 bytes. Everything that fits is written in
// the header, so that the output is the same as that of other writers for
// normal files, and every reader that knows pax (GNU tar, bsdtar, Python)
// reads the rest.
//
// The data of a file is streamed: it is passed on to the sink as it is
// written, and only a header is held.

#include <cstddef>
#include <cstdint>
#include <string>

#include "common/formats/compress/sink.h"

namespace archive {

struct TarEntry {
  enum Type { FILE, DIRECTORY, SYMLINK, HARDLINK };

  TarEntry()
      : type(FILE), mode(0644), uid(0), gid(0), mtime(0), size(0) {}

  Type type;
  // The path in the archive, without a leading '/'. A directory gets a '/' at
  // its end.
  std::string path;
  // The target of a symlink, or the path of the entry that a hard link
  // points to.
  std::string link;
  uint32_t mode; // the permission bits, up to 07777
  uint64_t uid;
  uint64_t gid;
  std::string user;  // may be empty
  std::string group; // may be empty
  int64_t mtime;     // seconds since 1970
  uint64_t size;     // of a file: the bytes that write() must deliver
};

class TarWriter {
public:
  explicit TarWriter(compress::Sink &sink);

  TarWriter(const TarWriter &) = delete;
  TarWriter &operator=(const TarWriter &) = delete;

  // Starts an entry and writes its header. The previous entry must have
  // ended. A file with data is followed by write() and end(); end() is also
  // called for the other entries.
  bool begin(const TarEntry &entry, std::string &error);

  // The data of the current file: exactly entry.size bytes in all.
  bool write(const uint8_t *data, size_t size, std::string &error);

  // Ends the entry: checks that all of the data was written and pads it to
  // a multiple of 512 bytes.
  bool end(std::string &error);

  // Writes the end of the archive (two blocks of zeros). Nothing may be
  // written after it.
  bool finish(std::string &error);

  // The number of bytes that were passed on to the sink.
  uint64_t bytesWritten() const { return written; }

  // The number of entries that were started.
  uint64_t entryCount() const { return entries; }

private:
  bool put(const uint8_t *data, size_t size, std::string &error);

  compress::Sink &sink;
  bool inEntry;
  bool finished;
  bool failed;
  uint64_t dataLeft;
  uint64_t entrySize;
  uint64_t written;
  uint64_t entries;
};

} // namespace archive

#endif // OSXCROSS_COMMON_FORMATS_ARCHIVE_TAR_H
