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

#ifndef OSXCROSS_COMMON_FORMATS_ARCHIVE_STREAM_CPIO_H
#define OSXCROSS_COMMON_FORMATS_ARCHIVE_STREAM_CPIO_H

// A cpio archive inside a gzip, xz or bzip2 stream, read in one pass. The
// stream is decoded in pieces and fed to a CpioReader, so the memory does
// not depend on the size of the archive.

#include <string>

#include "common/formats/archive/cpio.h"
#include "common/formats/archive/source.h"

namespace archive {

enum CpioCompression { CPIO_GZIP, CPIO_XZ, CPIO_BZIP2 };

// Reads the stream in 'source' from offset 0, in order and in pieces of 64
// KiB, and gives the entries of the cpio archive to 'handler' as CpioReader
// does. The decoders look ahead to see whether another member or stream
// follows, so the source is not necessarily read to its end; the rest of
// it stays unread when the handler stops. A caller that needs every byte
// of the source, for a checksum, reads the rest itself
// (HashingSource::finish()). Fails if the compressed data is wrong or cut
// off, if the cpio archive is wrong, or if it ends without its trailer
// before the handler asked to stop. When the handler asks to stop, the
// rest of the stream is not decoded and its checksum is not checked. The
// positions in the entries are those of the decoded stream. The kinds of
// stream differ in what follows the data: gzip and bzip2 ignore bytes after
// the last member or stream that do not start another one, xz accepts only
// zero padding.
bool readCpioStream(CpioCompression compression, const Source &source,
                    CpioHandler &handler, std::string &error);

} // namespace archive

#endif // OSXCROSS_COMMON_FORMATS_ARCHIVE_STREAM_CPIO_H
