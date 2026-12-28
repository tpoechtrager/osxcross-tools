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
 *  exception for OpenSSL; see xc-unpack/COPYING.                      *
 ***********************************************************************/

#ifndef XC_UNPACK_HANDLER_CPIO_H
#define XC_UNPACK_HANDLER_CPIO_H

// The kinds of byte stream that hold a cpio archive and that the cpio
// commands read.

#include <cstdint>
#include <memory>
#include <string>

#include "common/formats/archive/source.h"
#include "common/formats/extract/extractor.h"
#include "handler/handler.h"

namespace handler {

enum CpioKind {
  PLAIN, // the file is the cpio archive
  GZIP,  // a gzip stream of it
  XZ,    // an xz stream of it
  BZIP2, // a bzip2 stream of it
  PBZX,  // a pbzx stream of it
  XIP    // the member Content of an Xcode .xip, a pbzx stream of it
};

// A cpio archive and where its tree goes. A cpio archive of a file is the
// whole tree. A cpio archive inside a package (Payload, Scripts) is the
// directory 'prefix' of it: the entries are listed and written below that
// path, and the entry "." of the archive is the directory itself.
struct CpioPart {
  explicit CpioPart(CpioKind kind = PLAIN)
      : kind(kind), mtime(0), segmented(false) {}

  CpioKind kind;
  std::string prefix; // empty: the tree is the whole listing
  // The time of the directory if the archive has no entry for it.
  uint64_t mtime;
  // A LargeSegmentedPayload: the segments of a large file are one entry.
  bool segmented;
};

// Whether 'source' is a cpio archive in a form that the cpio commands read
// (plain, gzip, xz, bzip2 or pbzx), by its first bytes. 'kind' tells which.
// CPIO_BROKEN: the magic of a compression is there, but the stream cannot
// be decoded as far as the first bytes ('error' says why). Sets
// 'unsupported' if the compression is unavailable.
enum CpioProbe { CPIO_NO, CPIO_YES, CPIO_BROKEN };

CpioProbe probeCpio(const archive::Source &source, CpioKind &kind,
                    std::string &error, bool &unsupported);

// "ls" and "cat <path>" of a cpio archive that is 'source'. The listing goes
// to the output of the context. The reason of a failure is in the context
// (its source is not used). 'path' of cat is as listed, so with the prefix.
Status listCpio(Context &context, const archive::Source &source,
                const CpioPart &part);
Status catCpio(Context &context, const archive::Source &source,
               const CpioPart &part, const std::string &path);

// "x" of a cpio archive in two passes: scan() checks the names, the
// selection and the destinations and finds the hard links without writing,
// then write() writes. The extractor must have its root ready for scan() as
// an extraction of a format that reads all entries first does, and
// startSecondPass() must be called between the two. Reasons come back in
// 'error'.
class CpioExtraction {
public:
  CpioExtraction(Context &context, const archive::Source &source,
                 const CpioPart &part, unpack::Extractor &extractor);
  ~CpioExtraction();

  bool scan(std::string &error);
  bool write(std::string &error);

private:
  struct Impl;
  std::unique_ptr<Impl> impl;
};

// The handler of the commands for a cpio archive of that kind.
std::unique_ptr<Handler> createCpioHandler(CpioKind kind);

} // namespace handler

#endif // XC_UNPACK_HANDLER_CPIO_H
