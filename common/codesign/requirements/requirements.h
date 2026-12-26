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

#ifndef OSXCROSS_COMMON_CODESIGN_REQUIREMENTS_REQUIREMENTS_H
#define OSXCROSS_COMMON_CODESIGN_REQUIREMENTS_REQUIREMENTS_H

// Code requirements ("Code Signing Requirement Language" in Apple's
// documentation; requirement.h and reqmaker.h in libsecurity_codesigning):
// the compiled form, which is a big-endian sequence of operations, the
// text form, and their evaluation.
//
//   designated => identifier "com.example" and anchor apple generic and
//                 certificate leaf[subject.OU] = ABCDE12345

#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "common/base/plist/plist.h"
#include "common/base/util/bytes.h"
#include "common/codesign/blob/blob.h"

namespace requirements {

// The types of a requirement set.
constexpr uint32_t TypeHost = 1;
constexpr uint32_t TypeGuest = 2;
constexpr uint32_t TypeDesignated = 3;
constexpr uint32_t TypeLibrary = 4;
constexpr uint32_t TypePlugin = 5;

// A requirement blob (0xfade0c00) of an expression such as
// "identifier "a" and anchor apple". In a quoted string, \" is the only
// escape, as for Apple's csreq. 'escapedBackslash' also reads \\, which
// decompile() and Apple's codesign write for a backslash but csreq does not
// accept.
bool compileExpression(const std::string &text, util::Bytes &requirement,
                       std::string &error, bool escapedBackslash = false);

// Requirement text: an expression, which gives a requirement blob, or
// "type => expression" entries ("designated => ..."), which give a
// requirement set (0xfade0c01).
bool compile(const std::string &text, util::Bytes &blob, std::string &error);

// The entries of a requirement set (blob::MagicRequirements): the type of
// each requirement and its blob. It is written with blob::makeSuperBlob().
// Fails with the message "invalid requirement set" whatever is wrong with
// the set (see blob::RequirementSetProfile for what is accepted); then
// 'requirements' stays as it was. On success 'error' is cleared.
bool parseSet(const util::Bytes &blob, std::vector<blob::Entry> &requirements,
              std::string &error);

// The text of a requirement blob or set, as codesign -d -r- prints it.
bool decompile(const util::Bytes &blob, std::string &text,
               std::string &error);

// What a requirement is evaluated against.
struct Certificate {
  util::Bytes der;
  std::map<std::string, std::string> subject; // "CN", "OU", "O", ...
  std::set<std::string> extensions;           // OIDs, dotted
  // The extensions whose value is a UTF8String, by their OIDs. Apple writes
  // dates in this way.
  std::map<std::string, std::string> extensionTexts;
  std::set<std::string> policies;             // OIDs, dotted
};

struct Context {
  Context()
      : infoPlist(nullptr), entitlements(nullptr), platform(0),
        unchecked(nullptr) {}

  std::string identifier;
  util::Bytes cdHash;                    // 20 bytes
  std::vector<Certificate> certificates; // the signer first
  const plist::Value *infoPlist;
  const plist::Value *entitlements;
  // The platform byte of the CodeDirectory: 0 unless Apple signed the code as
  // part of an operating system. Not the platform of LC_BUILD_VERSION.
  uint32_t platform;
  // If set, evaluate() adds the names of the terms of the requirement that
  // need the keychains or services of macOS. Each of them is false.
  std::set<std::string> *unchecked;
};

// Whether a certificate is a root that "anchor apple" and "anchor apple
// generic" name: Apple Root CA, G2 or G3, as SecIsAppleTrustAnchor() of
// macOS 27.
bool isAppleRoot(const util::Bytes &der);

bool evaluate(const util::Bytes &requirement, const Context &context,
              bool &satisfied, std::string &error);

} // namespace requirements

#endif // OSXCROSS_COMMON_CODESIGN_REQUIREMENTS_REQUIREMENTS_H
