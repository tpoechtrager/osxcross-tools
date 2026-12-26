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
// nested code by its designated requirement (and its CDHash, for
// information), and symbolic links by their target.

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "bundle/bundle.h"
#include "common/base/plist/plist.h"
#include "common/base/util/bytes.h"
#include "common/base/util/regex.h"
#include "common/codesign/verify/signature.h"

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

// For Finder information or a resource fork, 'error' has a second line that
// names the attribute and the file.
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

// Whether the rules2 of a CodeResources file, or its rules with 'version1',
// are weak (SecStaticCode::hasWeakResourceRules() of Apple's
// libsecurity_codesigning): they are without "^.*" = true ("^Resources/" in
// version 1), or have an omit rule other than those of .DS_Store, Info.plist,
// PkgInfo and locversion.plist in the resource directory 'resources'
// (Bundle::resources).
bool hasWeakRules(const plist::Value &rules, bool version1,
                  const std::string &resources);

// The content directory (real path) and the rules of a bundle
// whose resources are being checked.
struct ResourceScope {
  std::string root;
  std::vector<Rule> rules;
};

struct ResourceOptions {
  ResourceOptions()
      : strict(false), strictSymlinks(false), strictSideband(false),
        scopes(nullptr) {}

  // Refuses version 1, the rules that hasWeakRules() finds, and FIFOs, sockets
  // and devices.
  bool strict;
  // A symbolic link must resolve to /System/ or /Library/ (absolute links),
  // or to a path that the rules of this bundle or of one of 'scopes'
  // include; else it is "file modified".
  bool strictSymlinks;
  bool strictSideband;
  // The hash types of the CodeDirectories (signature::HashTypeSHA1, ...).
  // A file must match its hash of each of them.
  std::vector<uint8_t> hashTypes;
  // The bundles that contain this one, the innermost one last. This bundle is
  // added to them while its nested code is checked.
  std::vector<ResourceScope> *scopes;
};

struct ResourceResult {
  ResourceResult()
      : status(verify::VALID), nestedCodeModified(false),
        invalidSymlink(false) {}

  verify::Status status; // of CodeResources itself
  std::string detail;
  // Each problem is a line as Apple's codesign prints it: "file added:
  // <path>", "file modified: <path>" or "file missing: <path>".
  std::vector<std::string> problems;
  // The first problem that was found is nested code that does not satisfy its
  // sealed requirement, or a link that 'strictSymlinks' rejects.
  bool nestedCodeModified;
  bool invalidSymlink;
};

// Checks the signature of the nested code at 'path' (a full path; any file or
// directory that CodeResources seals as nested code) and tells whether every
// architecture satisfies 'requirement'. Code whose signature is not valid is
// up to the caller, who gets nothing about it from checkCodeResources().
typedef std::function<bool(const std::string &path,
                           const util::Bytes &requirement, bool &satisfied,
                           std::string &error)>
    NestedCodeCheck;

// Compares the bundle with its CodeResources, with the rules stored in them.
// Returns false after an error that ends the check.
bool checkCodeResources(const Bundle &bundle, const util::Bytes &data,
                        const ResourceOptions &options,
                        const NestedCodeCheck &nested, ResourceResult &result,
                        std::string &error);

} // namespace bundle

#endif // OSXCROSS_CODESIGN_BUNDLE_RESOURCES_H
