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

#ifndef OSXCROSS_CODESIGN_TESTS_HARNESS_SIGNATURES_H
#define OSXCROSS_CODESIGN_TESTS_HARNESS_SIGNATURES_H

// Changes signatures in ways in which codesign does not write them, for the
// tests of the verification.

#include <functional>
#include <string>
#include <vector>

#include "common/codesign/blob/blob.h"
#include "common/codesign/signature/code-directory.h"
#include "common/crypto/cms/cms.h"
#include "common/crypto/x509/x509.h"

namespace harness {

// The blobs of the signature of a thin Mach-O file.
std::vector<blob::Entry> readBlobs(const std::string &path);

// Replaces the signature of a thin Mach-O file. The blobs must fit into the
// space of the old one; one with a certificate has room to spare.
void writeBlobs(const std::string &path,
                const std::vector<blob::Entry> &blobs);

// Replaces the blob of a slot, or adds it.
void setBlob(std::vector<blob::Entry> &blobs, uint32_t slot,
             const util::Bytes &payload);

// Changes the CodeDirectory in 'slot'.
void editDirectory(
    std::vector<blob::Entry> &blobs,
    const std::function<void(signature::CodeDirectory &)> &edit,
    uint32_t slot = 0);

// Replaces the CMS signature with one over the CodeDirectories of 'blobs'.
// 'edit' may change their hashes in the signed attributes, and 'timestamper'
// makes a time-stamp token.
void signBlobs(
    std::vector<blob::Entry> &blobs, const x509::Identity &identity,
    const std::function<void(std::vector<cms::CodeDirectoryHash> &)> &edit =
        nullptr,
    const cms::Timestamper &timestamper = cms::Timestamper());

// Writes 'data' as CodeResources and seals it in the ad hoc signature of the
// thin main executable.
void sealResources(const std::string &executable,
                   const std::string &codeResources, const std::string &data);

// Writes a universal file with the thin files 'slices', each aligned to 16
// KiB as by lipo.
void writeUniversal(const std::string &path,
                    const std::vector<std::string> &slices);

// The identity of a PEM file with a key and the certificates.
x509::Identity readIdentity(const std::string &path);

} // namespace harness

#endif // OSXCROSS_CODESIGN_TESTS_HARNESS_SIGNATURES_H
