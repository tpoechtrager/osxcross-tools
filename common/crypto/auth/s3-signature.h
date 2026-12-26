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

#ifndef OSXCROSS_COMMON_CRYPTO_AUTH_S3_SIGNATURE_H
#define OSXCROSS_COMMON_CRYPTO_AUTH_S3_SIGNATURE_H

// Signature Version 4 of Amazon Web Services for requests to S3, in the
// header Authorization and with the hash of the whole body.

#include <cstdint>
#include <string>
#include <vector>

#include "common/base/http/response.h"

namespace auth {

struct AWSCredentials {
  std::string accessKeyID;
  std::string secretAccessKey;
  std::string sessionToken; // of temporary credentials, else empty
};

struct S3Request {
  std::string method;
  std::string host;   // as in the header Host
  std::string region; // of the bucket, such as "us-west-2"
  std::string path;   // from encodeS3Path()
  std::vector<http::Header> headers; // more headers to be signed
  std::string bodyHash; // the SHA-256 of the body in hexadecimal
};

// The path of a URL for an object: "/" and the key, where all bytes but
// letters, digits and "-._~/" are written as %XX.
std::string encodeS3Path(const std::string &key);

// The headers to send in addition to those of the request. 'time' is the
// current time in seconds since 1970; S3 refuses one that is more than 15
// minutes off.
std::vector<http::Header> signS3Request(const S3Request &request,
                                        const AWSCredentials &credentials,
                                        int64_t time);

} // namespace auth

#endif // OSXCROSS_COMMON_CRYPTO_AUTH_S3_SIGNATURE_H
