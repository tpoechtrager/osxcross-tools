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

// _CodeSignature/CodeResources: the rules that decide how each file of a
// bundle is sealed, and the hashes of the files. "rules" and "files" are
// the format of OS X 10.8 and older (SHA-1 of the files under
// Resources/); "rules2" and "files2" the current one, which also seals
// nested code by its CDHash and designated requirement, and symbolic
// links by their target.

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "bundle/bundle.h"
#include "common/base/plist/plist.h"
#include "common/base/util/bytes.h"
#include "common/base/util/regex.h"

namespace bundle {

struct Rule {
  Rule() : weight(1), omit(false), optional(false), nested(false) {}

  std::string pattern; // a POSIX extended regular expression
  double weight;
  bool omit;     // not sealed
  bool optional; // may be missing
  bool nested;   // code in it is sealed by its signature
  // Compiled as Apple's codesign does with regcomp(REG_EXTENDED); null if
  // the pattern is invalid.
  std::shared_ptr<util::Regex> regex;
};

struct Rules {
  std::vector<Rule> rules;  // "rules" for "files"
  std::vector<Rule> rules2; // "rules2" for "files2"
};

// The rules that Apple's codesign uses by default for a bundle whose
// resource directory is 'resources' (Bundle::resources): those of a macOS
// bundle with Contents/ or a versioned framework, with 'resources' in
// place of "Resources/", or those of a shallow bundle for "".
Rules getDefaultRules(const std::string &resources);

// The rule with the highest weight that matches the path; nullptr if none
// matches.
const Rule *matchRule(const std::vector<Rule> &rules, const std::string &path);

// What the caller knows of nested code: its CDHash (20 bytes) and its
// designated requirement as text. 'path' is the full path of the bundle or
// the Mach-O file.
typedef std::function<bool(const std::string &path, util::Bytes &cdHash,
                           std::string &requirement, std::string &error)>
    NestedCodeInfo;

// The nested code of a bundle, deepest first, in the order in which it
// must be signed: directories with a dot in their name and Mach-O files
// in the places where macOS bundles have nested code (Frameworks/,
// PlugIns/, MacOS/, ...), also in shallow bundles.
bool findNestedCode(const Bundle &bundle, std::vector<std::string> &paths,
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

bool checkSideband(const std::string &path, Sideband mode, std::string &error);

bool checkMainSideband(const Bundle &bundle, Sideband mode,
                       std::string &error);

// The content of CodeResources for the bundle as it is now. 'sha1' adds
// the SHA-1 "hash" to the entries of files2, which systems before macOS
// 10.11.4 and iOS 11 need.
bool buildCodeResources(const Bundle &bundle, bool sha1,
                        const NestedCodeInfo &nested, util::Bytes &data,
                        std::string &error, Sideband mode = CHECK_XATTRS);

// Whether the CodeResources 'data' of a bundle has only version 1 rules
// ('version1') or weak rules (SecStaticCode::hasWeakResourceRules() of
// Apple's libsecurity_codesigning): rules2 without "^.*" = true, or an omit
// rule other than those of .DS_Store, Info.plist, PkgInfo and
// locversion.plist in the resource directory 'resources'
// (Bundle::resources).
bool hasWeakRules(const util::Bytes &data, const std::string &resources,
                  bool &version1);

// The content directory (real path) and the rules of files2 of a bundle
// whose resources are being checked.
struct ResourceScope {
  std::string root;
  std::vector<Rule> rules;
};

// Compares the bundle with its CodeResources, with the rules stored in
// them. Each problem is a line as Apple's codesign prints it: "file
// modified: <path>", "file added: <path>" or "file missing: <path>".
// With 'strictSymlinks', a symbolic link must resolve to /System/ or
// /Library/ (absolute links), or to a path that the rules of this bundle
// or of one of 'scopes', the bundles that contain it, include; else it is
// "file modified". 'invalidSymlink' tells whether the first problem is
// such a link. The scope of this bundle is on 'scopes' while 'nested' is
// called.
bool checkCodeResources(const Bundle &bundle, const util::Bytes &data,
                        const NestedCodeInfo &nested,
                        std::vector<std::string> &problems,
                        std::string &error, bool strictSymlinks = false,
                        bool strictSideband = false,
                        std::vector<ResourceScope> *scopes = nullptr,
                        bool *invalidSymlink = nullptr);

} // namespace bundle

#endif // OSXCROSS_CODESIGN_BUNDLE_RESOURCES_H
