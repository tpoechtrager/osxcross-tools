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

#ifndef OSXCROSS_CODESIGN_BUNDLE_RESOURCES_H
#define OSXCROSS_CODESIGN_BUNDLE_RESOURCES_H

// Making _CodeSignature/CodeResources (common/codesign/bundle/resources.h) for
// a bundle that is signed.

#include <functional>
#include <string>
#include <vector>

#include "common/base/util/bytes.h"
#include "common/codesign/bundle/bundle.h"
#include "common/codesign/bundle/resources.h"

namespace bundle {

// What the caller knows of nested code: its CDHash (20 bytes) and its
// designated requirement as text. 'path' is the full path of the bundle or
// the Mach-O file.
typedef std::function<bool(const std::string &path, util::Bytes &cdHash,
                           std::string &requirement, std::string &error)>
    NestedCodeInfo;

// The nested code of a bundle, deepest first, in the order in which it
// must be signed: directories with a dot in their name and Mach-O files
// in the places where macOS bundles have nested code (Frameworks/,
// PlugIns/, MacOS/, ...), also in shallow bundles. A nested bundle must have
// its content itself, not a link to it (hasOwnContents()). 'strict' is as
// in ResourceOptions.
bool findNestedCode(const Bundle &bundle, bool strict,
                    std::vector<std::string> &paths, std::string &error);

// The first file in a place for nested code that is not Mach-O and has no
// signature in its extended attributes, or an empty path. Apple's codesign
// takes every file there as code, which has to be signed before the bundle.
bool findUnsignedFile(const Bundle &bundle, bool strict, std::string &path,
                      std::string &error);

enum SidebandMode { IGNORE_XATTRS, CHECK_XATTRS, STRIP_XATTRS };

struct Attribute {
  std::string path;
  std::string name;
  util::Bytes value;
};

struct Sideband {
  Sideband(SidebandMode mode) : mode(mode), pending(nullptr) {}

  SidebandMode mode;
  std::vector<Attribute> *pending;
};

bool stripAttributes(const std::vector<Attribute> &attributes,
                     std::string &error);

// The function of the same name without a mode if it is CHECK_XATTRS.
bool checkSideband(const std::string &path, Sideband mode, std::string &error);

bool checkMainSideband(const Bundle &bundle, Sideband mode,
                       std::string &error);

// The content of CodeResources for the bundle as it is now. The entries of
// files2 have a hash for each of 'hashTypes', the types of the CodeDirectories
// of the signature. The verification wants all of them. Systems before macOS
// 10.11.4 and iOS 11 need SHA-1. 'strict' refuses FIFOs, sockets and devices,
// which are ignored otherwise.
bool buildCodeResources(const Bundle &bundle,
                        const std::vector<uint8_t> &hashTypes, bool strict,
                        const NestedCodeInfo &nested, util::Bytes &data,
                        std::string &error, Sideband mode = CHECK_XATTRS);

} // namespace bundle

#endif // OSXCROSS_CODESIGN_BUNDLE_RESOURCES_H
