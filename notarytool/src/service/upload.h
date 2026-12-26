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
 *  exception for OpenSSL; see notarytool/COPYING.                     *
 ***********************************************************************/

#ifndef OSXCROSS_NOTARYTOOL_SERVICE_UPLOAD_H
#define OSXCROSS_NOTARYTOOL_SERVICE_UPLOAD_H

// The upload of a submission to Apple's storage at Amazon S3, as one request.

#include <cstdint>
#include <functional>
#include <string>

#include "common/base/platform/platform.h"
#include "service/client.h"
#include "service/clock.h"
#include "service/failure.h"
#include "service/log.h"

namespace service {

// S3 takes no more in one request.
constexpr uint64_t MaxUploadSize = uint64_t(5) << 30;

// The SHA-256 of the whole file in hexadecimal.
bool hashFile(const platform::FileReader &file, std::string &hash,
              std::string &error);

// 'hash' is that of hashFile(). A file that has changed since then is not
// accepted. 'accelerated' selects the address for S3 Transfer Acceleration.
// 'onProgress' gets the number of bytes that were sent; it starts again at 0
// after a temporary failure.
bool upload(const platform::FileReader &file, const std::string &hash,
            const UploadTicket &ticket, bool accelerated, Clock &clock,
            const Log &log, const std::function<void(uint64_t)> &onProgress,
            Failure &failure);

} // namespace service

#endif // OSXCROSS_NOTARYTOOL_SERVICE_UPLOAD_H
