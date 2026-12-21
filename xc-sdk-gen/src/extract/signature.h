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
 *  exception for OpenSSL; see xc-sdk-gen/COPYING.                     *
 ***********************************************************************/

#ifndef XC_SDK_GEN_EXTRACT_SIGNATURE_H
#define XC_SDK_GEN_EXTRACT_SIGNATURE_H

// --verify-signature: Apple's signature of a XAR archive (an .xip or a
// package of the Command Line Tools), with the current time.

#include <string>

#include "common/formats/archive/xar.h"

namespace extract {

// Checks the signature of 'xar' (common/formats/archive/xar-signature.h).
// On success 'text' is the line for the user ("Apple signature: ok (...)").
// On failure 'error' starts with 'label' (the file, and the package in it)
// and says whether the archive is not signed, the signature is not valid or
// not supported, or the signer is not trusted. The data of the members is
// not checked.
bool checkAppleSignature(const archive::XarReader &xar,
                         const std::string &label, std::string &text,
                         std::string &error);

} // namespace extract

#endif // XC_SDK_GEN_EXTRACT_SIGNATURE_H
