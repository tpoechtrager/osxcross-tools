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

#ifndef XC_UNPACK_HANDLER_XIP_H
#define XC_UNPACK_HANDLER_XIP_H

// An Xcode .xip: a XAR archive whose member Content is a pbzx stream of an
// odc cpio archive. The commands work on the entries of that cpio archive.
// The chunks are decoded in order on several threads (-j) and the cpio
// entries are read and written on one. A pbzx file with a cpio archive in
// it (the Payload of a package) uses the same code.

#include "common/formats/archive/cpio.h"
#include "common/formats/extract/extractor.h"
#include "handler/handler.h"

namespace handler {

// The entry of the extractor for a cpio entry (defined with the cpio
// handler).
unpack::Entry cpioToExtractEntry(const archive::CpioEntry &entry);

// Feeds the cpio archive of the Content to 'handler' until its trailer or
// until the handler stops. 'complete' is true if the trailer was read.
bool runXipCpio(Context &context, archive::CpioHandler &handler,
                bool &complete);

// The same for a pbzx stream that is the whole source, or a part of it that
// the caller cut out (a Payload of a package).
bool runPbzxCpio(Context &context, const archive::Source &pbzx,
                 archive::CpioHandler &handler, bool &complete);

// The first bytes of the decoded pbzx stream (at most 'size'); 'count' is
// how many there are. Reads as many chunks as it needs. Fails if the chunk
// table cannot be read or a chunk does not decode that far. Sets
// 'unsupported' for a missing codec.
bool pbzxHead(const archive::Source &pbzx, uint8_t *head, size_t size,
              size_t &count, std::string &error, bool &unsupported);

// Writes the decoded pbzx stream to the output of the context.
bool streamPbzx(Context &context, const archive::Source &pbzx);

// Checks the SHA-1 of the Content against the table of contents, unless
// --no-verify, if the whole stream was read ('complete'), and says what was
// checked. False, with the reason, if it differs.
bool verifyXipContent(Context &context, bool complete);

// The commands of the .xip that are not those of a cpio archive.
Status xipInfo(Context &context);
Status xipStream(Context &context);
Status xipBench(Context &context);
Status xipExtract(Context &context);

// "x" of a pbzx file that holds odc, in one pass as for a .xip.
Status pbzxExtract(Context &context);

} // namespace handler

#endif // XC_UNPACK_HANDLER_XIP_H
