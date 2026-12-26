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

#ifndef OSXCROSS_COMMON_CODESIGN_BUNDLE_DETACHED_H
#define OSXCROSS_COMMON_CODESIGN_BUNDLE_DETACHED_H

// The signature of a bundle without a main executable. Apple's codesign
// signs its Info.plist as the code and keeps each blob of the signature in
// a file of _CodeSignature/, next to CodeResources. See
// common/codesign/signature/separate.h for the names.

#include <string>
#include <vector>

#include "common/base/util/bytes.h"
#include "common/codesign/bundle/bundle.h"
#include "common/codesign/signature/embedded.h"
#include "common/codesign/verify/signature.h"

namespace bundle {

// What the names of the extended attributes start with that hold the
// signature of a file that is not Mach-O.
extern const char AttributePrefix[];

// Whether 'data', which is Mach-O, has only relocatable objects and static
// archives. They are signed as files that are not Mach-O, even when a
// universal header wraps them.
bool isObjectOrArchive(const util::Bytes &data);

// Reads that signature: NOT_SIGNED without one, INVALID with 'error' for a
// damaged one.
verify::Status readAttributeSignature(const std::string &path,
                                      signature::EmbeddedSignature &embedded,
                                      std::string &error);

// The path of the file of _CodeSignature/ that holds the blob 'name'.
std::string getDetachedPath(const Bundle &bundle, const std::string &name);

// The files in _CodeSignature that hold the signature of the Info.plist.
void listDetachedFiles(const Bundle &bundle, std::vector<std::string> &paths);

// True if the bundle has _CodeSignature/CodeDirectory.
bool hasDetachedSignature(const Bundle &bundle);

// Whether a file of _CodeSignature/ with this name holds a blob of the
// signature.
bool isDetachedFile(const std::string &name);

// Reads the files as one signature. Fails with "code object is not signed
// at all" without _CodeSignature/CodeDirectory.
bool readDetachedSignature(const Bundle &bundle,
                           signature::EmbeddedSignature &embedded,
                           std::string &error);

} // namespace bundle

#endif // OSXCROSS_COMMON_CODESIGN_BUNDLE_DETACHED_H
