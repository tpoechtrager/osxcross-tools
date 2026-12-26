/***********************************************************************
 *  OSXCross codesign                                                  *
 *  Copyright (C) 2026 by Thomas Poechtrager                           *
 *  t.poechtrager@gmail.com                                            *
 *                                                                     *
 *  SPDX-License-Identifier: GPL-2.0-only                              *
 *                                                                     *
 *  This program is free software; you can redistribute it and/or      *
 *  modify it under the terms of the GNU General Public License        *
 *  version 2 as published by the Free Software Foundation, with an    *
 *  exception for OpenSSL; see codesign/COPYING.                       *
 ***********************************************************************/

#ifndef OSXCROSS_CODESIGN_BUNDLE_DETACHED_H
#define OSXCROSS_CODESIGN_BUNDLE_DETACHED_H

// The signature of a bundle without a main executable. Apple's codesign
// signs its Info.plist as the code and keeps each blob of the signature in
// a file of _CodeSignature/, next to CodeResources. See
// common/codesign/signature/separate.h for the names.

#include <string>
#include <vector>

#include "bundle/bundle.h"
#include "common/base/util/bytes.h"
#include "common/codesign/signature/embedded.h"
#include "common/codesign/verify/signature.h"

namespace bundle {

class Changes;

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

bool prepareDetachedSignature(const Bundle &bundle,
                              const util::Bytes &superBlob,
                              Changes &changes, std::string &error);

// Writes the blobs of a SuperBlob into the files and removes those of an
// older signature that the new one does not have, as Apple's codesign
// does.
bool writeDetachedSignature(const Bundle &bundle, const util::Bytes &superBlob,
                            std::string &error);

// Removes the files of the signature, CodeResources included. The
// directory stays, as with Apple's codesign.
bool removeDetachedSignature(const Bundle &bundle, std::string &error);

} // namespace bundle

#endif // OSXCROSS_CODESIGN_BUNDLE_DETACHED_H
