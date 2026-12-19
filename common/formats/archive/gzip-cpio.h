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

#ifndef OSXCROSS_COMMON_FORMATS_ARCHIVE_GZIP_CPIO_H
#define OSXCROSS_COMMON_FORMATS_ARCHIVE_GZIP_CPIO_H

// A cpio archive inside a gzip stream, read in one pass: the Archive.pax.gz
// of the installer packages of Xcode 1 and 2, and the Payload of the Xcode 4
// installer for Lion. The stream is decoded in pieces and fed to a
// CpioReader, so the memory does not depend on the size of the archive (the
// Payload of the Lion installer is 3 GB).

#include <string>

#include "common/formats/archive/cpio.h"
#include "common/formats/archive/source.h"

namespace archive {

// Reads 'gzip' from offset 0, in order and in pieces of 64 KiB (a caller may
// rely on that, for a checksum of the bytes), and gives the entries of the
// cpio archive to 'handler' as CpioReader does. It reads up to the end of the
// last gzip member and a little more (the decoder looks ahead to see whether
// another member follows), not necessarily to the end of the source: bytes
// after the last member that are not gzip stay unread, as does the rest of
// the source when the handler stops. A caller that needs every byte of the
// source, for a checksum, reads the rest itself (HashingSource::finish()).
// Fails if the
// gzip data is wrong or cut off, if the cpio archive is wrong, or if it ends
// without its trailer before the handler asked to stop. When the handler
// asks to stop, the rest of the stream is not decoded and its checksum is
// not checked. The positions in the entries are those of the decoded stream.
bool readGzipCpio(const Source &gzip, CpioHandler &handler,
                  std::string &error);

} // namespace archive

#endif // OSXCROSS_COMMON_FORMATS_ARCHIVE_GZIP_CPIO_H
