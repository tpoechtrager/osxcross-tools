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

#include "common/formats/archive/xar-member.h"

#include <memory>

#include "common/base/util/bytes.h"
#include "common/base/util/text.h"
#include "common/crypto/crypto.h"
#include "common/formats/archive/range.h"

namespace archive {

namespace {

bool isHashStyle(const std::string &style) {
  return style == "sha1" || style == "sha256";
}

void report(const MemberChecks &checks, bool done, const std::string &what) {
  if (!checks.report)
    return;

  if (done)
    checks.report->checked(what);
  else
    checks.report->notChecked(what);
}

// Checks the checksum of the stored bytes of a member, if there is one that
// is known and 'verify' is set.
bool verifyRange(const Source &source, const XarFile &data, uint64_t offset,
                 uint64_t length, const std::string &algorithm,
                 const std::string &expected, const MemberChecks &checks,
                 std::string &error) {
  const bool stored = data.encoding == XarFile::STORED;
  const std::string style = util::asciiLower(algorithm);

  if (checks.verify && isHashStyle(style)) {
    std::string digest;

    if (!hashRange(source, offset, length, style == "sha256", digest, error))
      return false;

    if (digest != util::asciiLower(expected)) {
      error = "the " + style + " of " +
              (stored ? "'" : "the stored data of '") + data.path +
              "' does not match the table of contents: the file is damaged";
      return false;
    }

    report(checks, true,
           stored ? "checksum of the member (" + style + ")"
                  : "checksum of the stored member (" + style + ")");
  } else {
    report(checks, false, "checksum of the member");
  }

  return true;
}

// Passes the bytes on to the sink and to a hasher.
class TeeSink : public compress::Sink {
public:
  TeeSink(compress::Sink &sink, crypto::Hasher &hasher)
      : sink(sink), hasher(hasher) {}

  bool write(const uint8_t *data, size_t size) override {
    hasher.update(data, size);
    return sink.write(data, size);
  }

private:
  compress::Sink &sink;
  crypto::Hasher &hasher;
};

class DiscardSink : public compress::Sink {
public:
  bool write(const uint8_t *, size_t) override { return true; }
};

} // unnamed namespace

const XarFile *findLinkData(const XarReader &reader, const XarFile &file) {
  if (file.type != "hardlink" || file.typeLink.empty() ||
      file.typeLink == "original")
    return &file;

  for (const XarFile &other : reader.files()) {
    if (other.id == file.typeLink)
      return &other;
  }

  return nullptr;
}

const XarFile *findStrictLinkData(const XarReader &reader,
                                  const XarFile &file, std::string &error) {
  if (file.type != "hardlink" || file.typeLink.empty() ||
      file.typeLink == "original")
    return &file;

  const XarFile *found = nullptr;

  for (const XarFile &other : reader.files()) {
    if (other.id != file.typeLink)
      continue;

    if (found != nullptr) {
      error = "'" + file.path + "' is a hard link to an id that two entries "
              "have";
      return nullptr;
    }

    found = &other;
  }

  if (found == nullptr) {
    error = "the hard link '" + file.path +
            "' refers to an entry that does not exist";
    return nullptr;
  }

  const bool holdsData =
      found->type == "file" ||
      (found->type == "hardlink" &&
       (found->typeLink.empty() || found->typeLink == "original"));

  if (found == &file || !holdsData) {
    error = "the hard link '" + file.path +
            "' does not refer to the original of a regular file";
    return nullptr;
  }

  return found;
}

bool checkStoredBytes(const Source &source, const XarFile &data,
                      uint64_t offset, uint64_t length,
                      const MemberChecks &checks, std::string &error) {
  if (data.encoding == XarFile::STORED) {
    if (length != data.size) {
      error = "the stored length of '" + data.path + "' differs from its size";
      return false;
    }

    if (!data.extractedChecksumStyle.empty()) {
      if (!verifyRange(source, data, offset, length,
                       data.extractedChecksumStyle, data.extractedChecksum,
                       checks, error))
        return false;

      if (data.archivedChecksumStyle.empty() ||
          (data.archivedChecksumStyle == data.extractedChecksumStyle &&
           data.archivedChecksum == data.extractedChecksum))
        return true;
    }
  }

  return verifyRange(source, data, offset, length, data.archivedChecksumStyle,
                     data.archivedChecksum, checks, error);
}

bool readMember(const XarReader &reader, const XarFile &data,
                compress::Sink &sink, const MemberChecks &checks,
                std::string &error) {
  const std::string style = util::asciiLower(data.extractedChecksumStyle);
  const bool check = data.encoding != XarFile::STORED && checks.verify &&
                     isHashStyle(style);

  if (!check)
    return reader.readData(data, sink, error);

  std::unique_ptr<crypto::Hasher> hasher = crypto::getBackend().createHasher(
      style == "sha256" ? crypto::SHA256 : crypto::SHA1);
  TeeSink tee(sink, *hasher);

  if (!reader.readData(data, tee, error))
    return false;

  uint8_t digest[32];
  hasher->finish(digest);

  if (util::toHex(digest, style == "sha256" ? 32 : 20) !=
      util::asciiLower(data.extractedChecksum)) {
    error = "the " + style + " of the decoded content of '" + data.path +
            "' does not match the table of contents: the file is damaged";
    return false;
  }

  report(checks, true, "checksum of the decoded member (" + style + ")");
  return true;
}

bool checkMember(const XarReader &reader, const Source &source,
                 const XarFile &file, const MemberChecks &checks,
                 std::string &error) {
  uint64_t offset = 0, length = 0;

  if (!reader.dataRange(file, offset, length, error) ||
      !checkStoredBytes(source, file, offset, length, checks, error))
    return false;

  DiscardSink sink;
  return file.encoding == XarFile::STORED ||
         readMember(reader, file, sink, checks, error);
}

} // namespace archive
