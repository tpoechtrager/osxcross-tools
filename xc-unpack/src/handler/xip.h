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
// entries are read and written on one.

#include "common/formats/archive/cpio.h"
#include "extract/extractor.h"
#include "handler/handler.h"

namespace handler {

// The entry of the extractor for a cpio entry (defined with the cpio
// handler).
extract::Entry cpioToExtractEntry(const archive::CpioEntry &entry);

// Feeds the cpio archive of the Content to 'handler' until its trailer or
// until the handler stops. 'complete' is true if the trailer was read.
bool runXipCpio(Context &context, archive::CpioHandler &handler,
                bool &complete);

// Checks the SHA-1 of the Content against the table of contents, unless
// --no-verify, if the whole stream was read ('complete'), and says what was
// checked. False, with the reason, if it differs.
bool verifyXipContent(Context &context, bool complete);

// The commands of the .xip that are not those of a cpio archive.
Status xipInfo(Context &context);
Status xipStream(Context &context);
Status xipExtract(Context &context);

} // namespace handler

#endif // XC_UNPACK_HANDLER_XIP_H
