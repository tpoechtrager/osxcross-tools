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

#include "service/upload.h"

#include <algorithm>
#include <cerrno>
#include <memory>
#include <vector>

#include "common/base/http/http.h"
#include "common/base/util/text.h"
#include "common/crypto/auth/s3-signature.h"
#include "common/crypto/crypto.h"
#include "service/exchange.h"

namespace service {

namespace {

// The only bucket that Apple names for firewalls. Another one would get the
// software and a signature that is valid for it.
const char *const Bucket = "notary-submissions-prod";
const char *const Region = "us-west-2";

constexpr int Attempts = 3;
constexpr int TimeoutSeconds = 12 * 60 * 60; // the credentials end then
// S3 may need some time after the last byte of a large file.
constexpr int StallSeconds = 5 * 60;
constexpr size_t BufferSize = 1 << 20;
const char *const ChangedText = "the file was changed during the upload";

std::string finish(crypto::Hasher &hasher) {
  util::Bytes digest(crypto::getDigestSize(hasher.getAlgorithm()));
  hasher.finish(digest.data());
  return util::toHex(digest);
}

// Whether the file still has the size of the open file and this time.
bool isUnchanged(const platform::FileReader &file, int64_t modificationTime) {
  platform::FileInfo info;
  return file.getInfo(info) && info.size == file.getSize() &&
         info.modificationTime == modificationTime;
}

// The file while it is sent.
class FileBody : public http::BodySource {
public:
  FileBody(const platform::FileReader &file, const FileState &state,
           const std::function<void(uint64_t)> &onProgress)
      : file(file), state(state), onProgress(onProgress),
        hasher(crypto::getBackend().createHasher(crypto::SHA256)), offset(0) {}

  bool read(char *buffer, size_t size, size_t &count,
            std::string &error) override {
    const uint64_t left = file.getSize() - offset;
    size = static_cast<size_t>(std::min<uint64_t>(size, left));

    if (!file.read(offset, buffer, size, count)) {
      error = failure = "cannot read the file: " +
                        platform::getErrorMessage(errno);
      return false;
    }

    hasher->update(buffer, count);
    offset += count;

    // Without its last bytes, the request has no effect.
    if (count < size ||
        (count > 0 && offset == file.getSize() &&
         (finish(*hasher) != state.hash ||
          !isUnchanged(file, state.modificationTime)))) {
      error = failure = ChangedText;
      return false;
    }

    onProgress(offset);
    return true;
  }

  bool isComplete() const { return offset == file.getSize(); }

  // Not empty if the file is the reason of a failed request.
  std::string failure;

private:
  const platform::FileReader &file;
  const FileState &state;
  const std::function<void(uint64_t)> &onProgress;
  std::unique_ptr<crypto::Hasher> hasher;
  uint64_t offset;
};

// The text of an element without attributes in the short XML of an error.
std::string getElement(const std::string &xml, const std::string &name) {
  const size_t start = xml.find("<" + name + ">");
  const size_t end = xml.find("</" + name + ">", start);

  if (start == std::string::npos || end == std::string::npos)
    return std::string();

  return xml.substr(start + name.size() + 2, end - start - name.size() - 2);
}

// Whether S3 may have stored the file. With 503, it says that it did not.
bool mayBeStored(const http::Response &response) {
  return !response.status || response.status / 100 == 2 ||
         (response.status / 100 == 5 && response.status != 503);
}

void explain(const http::Response &response, const std::string &host,
             const Log &log, Clock &clock, Failure &failure) {
  const std::string xml = util::toString(response.body);
  const std::string code = getElement(xml, "Code");
  const std::string detail =
      log.clean(code + ": " + getElement(xml, "Message"));
  failure.temporary = isTemporary(response.status) || code == "RequestTimeout";
  failure.retryAfter = getRetryDelay(response);
  failure.text = host + " refused the upload (status " +
                 std::to_string(response.status) +
                 (code.empty() ? "" : ", " + detail) + ")";

  if (response.status == 403) {
    const std::string note = checkClock(response, clock);

    if (!note.empty())
      failure.text += ". " + note;
  }
}

} // unnamed namespace

bool hashFile(const platform::FileReader &file, FileState &state,
              std::string &error) {
  platform::FileInfo info;

  if (!file.getInfo(info)) {
    error = platform::getErrorMessage(errno);
    return false;
  }

  state.modificationTime = info.modificationTime;
  const std::unique_ptr<crypto::Hasher> hasher =
      crypto::getBackend().createHasher(crypto::SHA256);
  std::vector<uint8_t> buffer(BufferSize);
  uint64_t offset = 0;

  while (offset < file.getSize()) {
    const size_t size = static_cast<size_t>(
        std::min<uint64_t>(buffer.size(), file.getSize() - offset));
    size_t count = 0;

    if (!file.read(offset, buffer.data(), size, count)) {
      error = platform::getErrorMessage(errno);
      return false;
    }

    if (count < size)
      break;

    hasher->update(buffer.data(), count);
    offset += count;
  }

  if (offset < file.getSize() || !isUnchanged(file, state.modificationTime)) {
    error = "the file was changed while it was read";
    return false;
  }

  state.hash = finish(*hasher);
  return true;
}

bool upload(const platform::FileReader &file, const FileState &state,
            const UploadTicket &ticket, bool accelerated, Clock &clock,
            const Log &log, const std::function<void(uint64_t)> &onProgress,
            Failure &failure) {
  if (ticket.bucket != Bucket) {
    failure = Failure();
    failure.text = "Apple's service names the storage '" +
                   log.clean(ticket.bucket) +
                   "', which this program does not know. Nothing was uploaded";
    return false;
  }

  auth::S3Request signature;
  signature.method = "PUT";
  signature.host = std::string(Bucket) +
                   (accelerated ? ".s3-accelerate.amazonaws.com"
                                : ".s3." + std::string(Region) +
                                      ".amazonaws.com");
  signature.region = Region;
  signature.path = auth::encodeS3Path(ticket.object);
  signature.bodyHash = state.hash;

  http::Request request;
  request.method = signature.method;
  request.url.secure = true;
  request.url.host = request.url.hostHeader = signature.host;
  request.url.port = "443";
  request.url.path = signature.path;
  request.sourceSize = file.getSize();
  request.stallSeconds = StallSeconds;

  bool mayHaveWorked = false;

  for (int attempt = 1;; ++attempt) {
    if (!isUnchanged(file, state.modificationTime)) {
      failure = Failure();
      failure.text = ChangedText;
      failure.mayHaveWorked = mayHaveWorked;
      return false;
    }

    FileBody body(file, state, onProgress);
    http::Response response;
    request.source = &body;
    request.headers = auth::signS3Request(signature, ticket.credentials,
                                          clock.getTime());

    if (exchange(request, "PUT of the file to " + signature.host,
                 getDeadline(TimeoutSeconds), log, response, failure)) {
      if (response.status == 200)
        return true;

      explain(response, signature.host, log, clock, failure);
    } else if (!body.failure.empty()) {
      failure.text = body.failure;
      failure.temporary = false;
    }

    if (body.isComplete() && mayBeStored(response))
      mayHaveWorked = true;

    failure.mayHaveWorked = mayHaveWorked;

    if (!failure.temporary || attempt == Attempts)
      return false;

    onProgress(0);
    clock.sleep(std::max(5 * attempt, failure.retryAfter));
  }
}

} // namespace service
