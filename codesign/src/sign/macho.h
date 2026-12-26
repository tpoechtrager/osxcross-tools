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

#ifndef OSXCROSS_CODESIGN_SIGN_MACHO_H
#define OSXCROSS_CODESIGN_SIGN_MACHO_H

// Signing thin and universal Mach-O files.

#include <cstdint>
#include <string>
#include <vector>

#include "common/base/util/bytes.h"
#include "common/base/macho/image.h"
#include "sign/options.h"

namespace sign {

// The hash types that Apple's codesign (Security-61901.120.67, macOS 26.5)
// uses by default for the Mach-O file in 'data': SHA-1 for the primary
// CodeDirectory and SHA-256 for an alternate one in every architecture if
// one of them has a deployment target older than macOS 10.11.4, iOS 11,
// tvOS 11 or watchOS 12 (that is, before watchOS 26); SHA-256 alone
// otherwise, also for the other platforms.
std::vector<uint8_t> getDefaultHashTypes(const util::Bytes &data);

// The page size of the CodeDirectory as Apple's codesign
// (Security-61901.120.67) picks it: 16 KiB for arm64, arm64e and arm64_32,
// except for tvOS, iOS before 16 and watchOS before 9, whose oldest
// devices have 4 KiB pages; 4 KiB for the other CPUs.
uint32_t getDefaultPageSize(const macho::Image &image);

// Signs every architecture of the file in 'data', which is replaced on
// success by the signed file or, with options.external, by the detached
// signature. 'fileName' is the name without directories, for the
// identifier. Fails without changing 'data' if an architecture cannot be
// signed, for example because it already has a signature that is not a
// linker's and options.force is not set.
bool signMachO(util::Bytes &data, const std::string &fileName,
               const Options &options, std::string &error);

// The identifier that signMachO() gives the file with these options.
bool getMachOIdentifier(const util::Bytes &data, const std::string &fileName,
                        const Options &options, std::string &identifier,
                        std::string &error);

// Removes the signature of every architecture that has one. As with
// Apple's codesign, a file without a signature is no error, and a
// universal file is written again with its slices at multiples of 16 KiB.
// 'universalLimit' is that of Options.
bool removeMachOSignature(util::Bytes &data, std::string &error,
                          uint64_t universalLimit = macho::Fat32Limit);

} // namespace sign

#endif // OSXCROSS_CODESIGN_SIGN_MACHO_H
