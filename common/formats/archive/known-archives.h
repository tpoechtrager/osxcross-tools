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

#ifndef OSXCROSS_COMMON_FORMATS_ARCHIVE_KNOWN_ARCHIVES_H
#define OSXCROSS_COMMON_FORMATS_ARCHIVE_KNOWN_ARCHIVES_H

// The Xcode archives that Apple released without a signature that the tools
// can check (Xcode 1 to 3.2.x and the disk images of Xcode 4 to 5.1.1), known
// by size and hash. The table is built into the program from
// formats/known-archives/manifest.tsv (see the README there). An archive that
// is in it is the file that Apple released; nothing else about its contents
// is checked.

#include <cstddef>
#include <cstdint>
#include <string>

#include "common/formats/archive/source.h"

namespace archive {

// One line of the manifest. All strings are in static storage; a missing hash
// is a null pointer.
struct KnownArchive {
  uint64_t size;
  const char *sha256; // 64 lower case hexadecimal digits
  const char *sha1;   // 40 lower case hexadecimal digits
  const char *product;
  const char *version;
  const char *build;
  const char *sources; // "own", "xcr" or "own,xcr": who confirms the hash
  const char *fileName; // information only, never used to find an archive
};

enum KnownArchiveCheck {
  KNOWN_ARCHIVE_MATCH,
  KNOWN_ARCHIVE_NO_MATCH, // no entry with the size, or another hash
  KNOWN_ARCHIVE_FAILED    // reading the source failed
};

// The table built into the program, sorted by size.
const KnownArchive *getKnownArchives(size_t &count);

// For tests of the programs, which cannot use the real table: replaces the
// table that getKnownArchives() and the second checkKnownArchive() use, until
// the next call. A null 'table' brings the built-in one back. The array must
// stay valid and be sorted by size. Not thread safe.
void setKnownArchivesForTesting(const KnownArchive *table, size_t count);

// Looks for 'source' in 'table', which has 'count' entries sorted by size.
// Only the entries with the size of the source count; if there is none,
// nothing is read. Otherwise the whole source is hashed with the algorithm
// of those entries (SHA-256 if the entry has one, else SHA-1; an algorithm
// is computed once, however many entries need it). On a match 'text' is the
// description, "Known archive: ok (...)" with 'verdict' and "Known archive
// (...)" without it, as describeAppleSignature() does. The source must not
// change while it is read.
KnownArchiveCheck checkKnownArchive(const Source &source,
                                    const KnownArchive *table, size_t count,
                                    bool verdict, std::string &text,
                                    std::string &error);

// The same with the table of the program.
KnownArchiveCheck checkKnownArchive(const Source &source, bool verdict,
                                    std::string &text, std::string &error);

// For a disk image that is a file as it was downloaded: if 'file' is a
// MacBinary file ("image.dmg.bin"), only its data fork is looked up, by the
// size and the hash of the fork, never the file as a whole. xcodereleases
// lists the fork. The description then ends with "; data fork of a MacBinary
// file". Any other file is looked up as it is. Otherwise as above.
KnownArchiveCheck checkKnownDiskImage(const Source &file,
                                      const KnownArchive *table, size_t count,
                                      bool verdict, std::string &text,
                                      std::string &error);

// The same with the table of the program.
KnownArchiveCheck checkKnownDiskImage(const Source &file, bool verdict,
                                      std::string &text, std::string &error);

} // namespace archive

#endif // OSXCROSS_COMMON_FORMATS_ARCHIVE_KNOWN_ARCHIVES_H
