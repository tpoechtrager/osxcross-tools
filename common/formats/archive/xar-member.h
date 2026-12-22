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

#ifndef OSXCROSS_COMMON_FORMATS_ARCHIVE_XAR_MEMBER_H
#define OSXCROSS_COMMON_FORMATS_ARCHIVE_XAR_MEMBER_H

// Operations on the members of a XAR archive that extraction, listing and
// signing share: finding the entry that holds the data of a hard link, and
// checking the stored bytes and the decoded content of a member against the
// checksums of the table of contents. The checks are not part of the reader:
// opening an archive or reading a member does not check them.

#include <string>

#include "common/formats/archive/source.h"
#include "common/formats/archive/xar.h"
#include "common/formats/compress/sink.h"

namespace archive {

// The entry that holds the data of a hard link, as listing needs it: the
// entry itself if it is not a link or is the original of its links, else the
// first entry with the id of its link. nullptr if there is none. Does not
// check what the entry is.
const XarFile *findLinkData(const XarReader &reader, const XarFile &file);

// The entry that holds the data of a hard link, for extraction: exactly one
// entry with the id of the link, and it must hold data itself (a file, or
// the original of the links), not be a link, a directory or a symbolic
// link. Returns 'file' itself if it is not a link or is the original.
// nullptr, with a reason, if the link is ambiguous, dangling or wrong.
const XarFile *findStrictLinkData(const XarReader &reader,
                                  const XarFile &file, std::string &error);

// Told what a check verified and what it did not.
class MemberReport {
public:
  virtual ~MemberReport() {}

  virtual void checked(const std::string &what) = 0;
  virtual void notChecked(const std::string &what) = 0;
};

// How the checks run. With 'verify' false they check only what does not
// need the checksums (the stored length of a stored member) and report the
// checksum as not checked. 'report' may be null.
struct MemberChecks {
  MemberChecks() : verify(true), report(nullptr) {}

  bool verify;
  MemberReport *report;
};

// Checks the stored bytes of a member against its archived checksum (and,
// for a stored member, its extracted checksum, which is the same data), if
// the checksum has a style that is known (sha1 or sha256). A damaged member
// must not reach the output, so call this before writing anything.
bool checkStoredBytes(const Source &source, const XarFile &data,
                      uint64_t offset, uint64_t length,
                      const MemberChecks &checks, std::string &error);

// Writes the content of a member to 'sink' and checks the checksum of the
// decoded content (<extracted-checksum>) of a compressed member after its
// last byte. Data that was written before a mismatch is not taken back.
bool readMember(const XarReader &reader, const XarFile &data,
                compress::Sink &sink, const MemberChecks &checks,
                std::string &error);

// Checks the stored bytes of a member and, for a compressed member, decodes
// it to check its size and the checksum of the content.
bool checkMember(const XarReader &reader, const Source &source,
                 const XarFile &file, const MemberChecks &checks,
                 std::string &error);

} // namespace archive

#endif // OSXCROSS_COMMON_FORMATS_ARCHIVE_XAR_MEMBER_H
