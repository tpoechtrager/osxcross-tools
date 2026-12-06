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

#include "macho/image.h"
#include "sign/options.h"
#include "util/bytes.h"

namespace sign {

// The hash types that Apple's codesign uses by default: SHA-1 for the
// primary CodeDirectory and SHA-256 for an alternate one if the deployment
// target is older than macOS 10.11.4, iOS 11, tvOS 11 or watchOS 4, whose
// kernels only check SHA-1; SHA-256 alone otherwise.
std::vector<uint8_t> getDefaultHashTypes(const macho::Image &image);

// The page size of the CodeDirectory: 16 KiB for arm64 and arm64e, as
// Apple's codesign on macOS 26 writes it, 4 KiB for the others.
uint32_t getDefaultPageSize(const macho::Image &image);

// Signs every architecture of the file in 'data', which is replaced on
// success. 'fileName' is the name without directories, for the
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
bool removeMachOSignature(util::Bytes &data, std::string &error);

} // namespace sign

#endif // OSXCROSS_CODESIGN_SIGN_MACHO_H
