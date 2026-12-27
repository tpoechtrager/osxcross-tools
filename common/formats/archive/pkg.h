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

#ifndef OSXCROSS_COMMON_FORMATS_ARCHIVE_PKG_H
#define OSXCROSS_COMMON_FORMATS_ARCHIVE_PKG_H

// Installer packages (.pkg, XAR archives) as a structure: the members
// "Payload" of the components, and the cpio archives in them. A flat
// component package has Bom, PackageInfo, Payload and Scripts at the top
// level; a product archive has a directory <name>.pkg with the same members
// for each component, and such a directory can hold further ones (a product
// inside a product). A component with files of 8 GiB or more has
// "LargeSegmentedPayload" instead of "Payload". This is only reading: it
// needs no extractor and writes nothing.

#include <functional>
#include <string>
#include <vector>

#include "common/formats/archive/cpio.h"
#include "common/formats/archive/source.h"
#include "common/formats/archive/xar.h"

namespace archive {

// The members called Payload or LargeSegmentedPayload of the components (see
// isComponentMember()), in the order of the table. Only members that
// have data count. A Payload that is compressed by the XAR itself (an
// encoding other than stored) is included too: it is the caller's decision
// what to do with it.
std::vector<const XarFile *> findPayloads(const XarReader &reader);

// Whether 'file' is a regular file with data called 'name' at the top level
// or in directories whose names all end with ".pkg".
bool isComponentMember(const XarFile &file, const std::string &name);

// The same for another member name of a component, such as "Scripts" or
// "Bom".
std::vector<const XarFile *> findComponentMembers(const XarReader &reader,
                                                  const std::string &name);

// How the bytes of a Payload start: a cpio archive in the odc or the new
// format, or a gzip, xz, bzip2 or pbzx stream (which should hold one). The
// last is also the pbz streams of the other codecs (see pbzx.h), of which not
// all can be decoded.
enum PayloadKind {
  PAYLOAD_CPIO,
  PAYLOAD_GZIP,
  PAYLOAD_XZ,
  PAYLOAD_BZIP2,
  PAYLOAD_PBZX,
  PAYLOAD_UNKNOWN
};

// Tells the kind of the data at the start of 'source' by its magic.
PayloadKind probePayload(const Source &source);

// Feeds the cpio archive in the Payload (or Scripts) member 'payload' to
// 'handler' as CpioReader does, decoding the gzip, xz, bzip2 or pbzx stream
// around it. Fails as listPayload() does.
bool readPayload(const XarReader &reader, const XarFile &payload,
                 CpioHandler &handler, std::string &error);

// Calls 'visit' with the name of every entry of the cpio archive in the
// Payload member 'payload', in the order of the archive (for a component
// package, "." first). Stops, successfully, when 'visit' returns false.
// Fails, with a reason, for a member that is not a cpio archive in one of
// the kinds above, for a stream or an archive that is damaged and for a
// member that the XAR encoded (not stored).
bool listPayload(const XarReader &reader, const XarFile &payload,
                 const std::function<bool(const std::string &)> &visit,
                 std::string &error);

} // namespace archive

#endif // OSXCROSS_COMMON_FORMATS_ARCHIVE_PKG_H
