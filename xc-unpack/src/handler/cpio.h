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

namespace handler {

enum CpioKind {
  PLAIN, // the file is the cpio archive
  GZIP,  // a gzip stream of it
  XZ,    // an xz stream of it
  BZIP2, // a bzip2 stream of it
  XIP    // the member Content of an Xcode .xip, a pbzx stream of it
};

} // namespace handler

#endif // XC_UNPACK_HANDLER_CPIO_H
