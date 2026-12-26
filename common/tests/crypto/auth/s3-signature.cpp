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

// The expected signatures are those of "Signature Calculations for the
// Authorization Header: Transferring Payload in a Single Chunk" in the
// reference of the API of Amazon S3, with the keys of its examples.

#include "common/crypto/auth/s3-signature.h"

#include "test-framework/test.h"

namespace {

const int64_t Time = 1369353600; // Fri, 24 May 2013 00:00:00 GMT

auth::AWSCredentials getCredentials() {
  auth::AWSCredentials credentials;
  credentials.accessKeyID = "AKIAIOSFODNN7EXAMPLE";
  credentials.secretAccessKey = "wJalrXUtnFEMI/K7MDENG/bPxRfiCYEXAMPLEKEY";
  return credentials;
}

std::string toText(const std::vector<http::Header> &headers) {
  std::string text;

  for (const http::Header &header : headers)
    text += header.name + ": " + header.value + "\n";

  return text;
}

} // unnamed namespace

TEST("the example GET Object") {
  auth::S3Request request;
  request.method = "GET";
  request.host = "examplebucket.s3.amazonaws.com";
  request.region = "us-east-1";
  request.path = auth::encodeS3Path("test.txt");
  request.headers = {{"Range", "bytes=0-9"}};
  request.bodyHash =
      "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855";
  CHECK_EQ(toText(auth::signS3Request(request, getCredentials(), Time)),
           "x-amz-content-sha256: " + request.bodyHash + "\n"
           "x-amz-date: 20130524T000000Z\n"
           "Authorization: AWS4-HMAC-SHA256 Credential=AKIAIOSFODNN7EXAMPLE/"
           "20130524/us-east-1/s3/aws4_request,SignedHeaders=host;range;"
           "x-amz-content-sha256;x-amz-date,Signature="
           "f0e8bdb87c964420e857bd35b5d6ed310bd44f0170aba48dd91039c6036bdb41"
           "\n");
}

TEST("the example PUT Object") {
  auth::S3Request request;
  request.method = "PUT";
  request.host = "examplebucket.s3.amazonaws.com";
  request.region = "us-east-1";
  request.path = auth::encodeS3Path("test$file.text");
  // The blanks do not count.
  request.headers = {{"Date", " Fri,  24 May 2013 00:00:00 GMT "},
                     {"x-amz-storage-class", "REDUCED_REDUNDANCY"}};
  request.bodyHash =
      "44ce7dd67c959e0d3524ffac1771dfbba87d2b6b4b4e99e42034a8b803f8b072";
  CHECK_CONTAINS(
      toText(auth::signS3Request(request, getCredentials(), Time)),
      ",SignedHeaders=date;host;x-amz-content-sha256;x-amz-date;"
      "x-amz-storage-class,Signature="
      "98ad721746da40c64f1a55b78f14c238d841ea1380cd77a1b5971af0ece108bd\n");
}

TEST("the token of temporary credentials is signed") {
  auth::S3Request request;
  request.method = "PUT";
  request.host = "bucket.example";
  request.region = "us-west-2";
  request.path = "/a";
  auth::AWSCredentials credentials = getCredentials();
  credentials.sessionToken = "token==";
  const std::string text =
      toText(auth::signS3Request(request, credentials, Time));
  CHECK_CONTAINS(text, "x-amz-security-token: token==\n");
  CHECK_CONTAINS(text, ";x-amz-date;x-amz-security-token,");
  // The other secret is never sent.
  CHECK(!ut::contains(text, credentials.secretAccessKey));
}

TEST("paths of objects") {
  CHECK_EQ(auth::encodeS3Path("prod/a-b_c.d~1"), "/prod/a-b_c.d~1");
  CHECK_EQ(auth::encodeS3Path("a b+c%/\xc3\xa9?#:"),
           "/a%20b%2Bc%25/%C3%A9%3F%23%3A");
}
