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

#ifndef OSXCROSS_COMMON_TESTS_HARNESS_XAR_FIXTURES_H
#define OSXCROSS_COMMON_TESTS_HARNESS_XAR_FIXTURES_H

// XAR archives (packages) made in the tests: a zlib table of stored blocks,
// members that are stored, and the checksums of crypto::hash().

#include <functional>
#include <string>

namespace harness {

// A zlib stream (RFC 1950) of stored deflate blocks, for data below 64 KiB.
std::string storeZlib(const std::string &data);

// An archive with the table '<toc>' + table + '</toc>' and the heap, with
// the header of version 1 and no table checksum.
std::string makeXar(const std::string &table, const std::string &heap);

// A <file> element of a stored member 'content' at 'offset' of the heap
// with its checksums, an unknown element and attribute.
std::string makeFileElement(const std::string &id, const std::string &name,
                            size_t offset, const std::string &content);

// The contents of the members of makeUnsignedPackage().
extern const char *const PackagePayload;
extern const char *const PackageScript;

// An unsigned package with the members Payload and Scripts, a directory and
// a gap in the heap, with <creation-time> of 2020.
std::string makeUnsignedPackage();

// A package with the member Payload and a CMS signature but no RSA signature,
// as the Command Line Tools for Xcode 27.3. 'sign' gets the SHA-1 of the
// compressed table (20 bytes) and returns the CMS signature. The data of the
// member is at the end.
std::string makeCmsPackage(
    const std::function<std::string(const std::string &digest)> &sign);

} // namespace harness

#endif // OSXCROSS_COMMON_TESTS_HARNESS_XAR_FIXTURES_H
