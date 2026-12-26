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

// Writing and removing the signature of a bundle without a main executable
// (common/codesign/bundle/detached.h).

#include <string>

#include "common/base/util/bytes.h"
#include "common/codesign/bundle/bundle.h"

namespace bundle {

class Changes;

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
