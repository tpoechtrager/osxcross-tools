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

#ifndef OSXCROSS_COMMON_TLS_OPENSSL_OPENSSL_H
#define OSXCROSS_COMMON_TLS_OPENSSL_OPENSSL_H

// The TLS backend with OpenSSL 3.0 or later, or LibreSSL. Included only by
// tls.cpp and by the test program of the build.

#include "common/tls/tls.h"

namespace tls {
namespace openssl {

const Backend &getBackend();

// Whether the program runs with the library whose headers it was compiled
// with. For the test program of the build.
bool checkLibraryVersion(std::string &error);

} // namespace openssl
} // namespace tls

#endif // OSXCROSS_COMMON_TLS_OPENSSL_OPENSSL_H
