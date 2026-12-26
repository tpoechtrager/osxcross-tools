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

#ifndef OSXCROSS_CODESIGN_POLICY_NAMES_H
#define OSXCROSS_CODESIGN_POLICY_NAMES_H

// How codesign spells the hash types and the flags of a CodeDirectory: in
// the options (-o, --digest-algorithm) and in the output of -d. The two
// spellings differ for one hash type: the option is "sha256_truncated", the
// output "sha256 (truncated)". One table has both.

#include <cstdint>
#include <string>
#include <vector>

#include "common/base/plist/plist.h"

namespace policy {

// The flag names in the order of the bits, joined by ",", as codesign -d
// prints them ("adhoc,runtime"); unknown bits are left out.
std::string getFlagNames(uint32_t flags);

// The value of codesign -o: names joined by "," (those of getFlagNames()
// and "library" for library-validation) or a number (decimal, 0x
// hexadecimal or 0 octal). A name may be shortened, as in "run" or "lib".
// "adhoc" is not a name here. Fails for an unknown name and names it in
// 'error'.
bool parseFlags(const std::string &text, uint32_t &flags,
                std::string &error);

// The value of the Info.plist key CSFlags, as Apple's codesign on macOS 26
// reads it: names joined by "," (those of getFlagNames() without "adhoc") or
// an integer. Numbers as strings and "library" are not accepted.
bool parseInfoPlistFlags(const plist::Value &value, uint32_t &flags);

// The name of a hash type in the output of -d: "sha1", "sha256",
// "sha256 (truncated)", "sha384"; "unknown" otherwise.
std::string getHashTypeName(uint8_t hashType);

// The hash types of the option --digest-algorithm: "sha1", "sha256",
// "sha256_truncated" and "sha384" joined by ",". They are appended to
// 'types', which is then sorted and without repetitions. Fails at the first
// name that is none of them, with the types before it appended.
bool parseHashTypes(const std::string &text, std::vector<uint8_t> &types);

} // namespace policy

#endif // OSXCROSS_CODESIGN_POLICY_NAMES_H
