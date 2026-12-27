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

struct FileState {
  std::string hash;         // SHA-256 in hexadecimal
  int64_t modificationTime; // as in platform::FileInfo
};

// Reads the whole file. It is an error if the file changes meanwhile.
bool hashFile(const platform::FileReader &file, FileState &state,
              std::string &error);

// 'state' is that of hashFile(). The upload of a file that has changed since
// then, also in its size, is not completed. 'accelerated' selects the address
// for S3 Transfer Acceleration. 'onProgress' gets the number of bytes that were
// sent; it starts again at 0 after a temporary failure.
bool upload(const platform::FileReader &file, const FileState &state,
            const UploadTicket &ticket, bool accelerated, Clock &clock,
            const Log &log, const std::function<void(uint64_t)> &onProgress,
            Failure &failure);

} // namespace service

#endif // OSXCROSS_NOTARYTOOL_SERVICE_UPLOAD_H
