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

#include "dmg/write.h"

#include <algorithm>
#include <cerrno>

#include "common/base/platform/platform.h"
#include "common/base/udif/trailer.h"
#include "common/base/util/file.h"
#include "dmg/encrypted.h"

namespace dmg {

namespace {

// What is behind the data, the old signature and trailer, is kept in memory
// for the way back. It is larger only if the image was not made by codesign.
constexpr uint64_t MaximumOldEnd = 64 << 20;

constexpr uint64_t Alignment = 4096;
constexpr size_t MagicSize = 4;
constexpr size_t CopySize = 1 << 20;

const char *const Changed = "the file changed while it was read";

// Copies the bytes from 'start' to 'end'.
bool copyData(const Source &source, uint64_t start, uint64_t end,
              platform::FileWriter &writer) {
  util::Bytes buffer(CopySize);

  for (uint64_t offset = start; offset < end;) {
    const size_t count = static_cast<size_t>(
        std::min<uint64_t>(end - offset, buffer.size()));

    if (!source.read(offset, buffer.data(), count)) {
      errno = EIO;
      return false;
    }

    if (!writer.write(buffer.data(), count))
      return false;

    offset += count;
  }

  return true;
}

// Replaces the file by a new one with 'head', the bytes of the image from
// 'start' to 'end' and 'tail'.
bool replaceImage(const std::string &path, const FileSource &source,
                  const util::Bytes &head, uint64_t start, uint64_t end,
                  const util::Bytes &tail, std::string &error) {
  bool changed = false;
  const bool replaced =
      util::replaceFile(path, [&](platform::FileWriter &writer) {
        if (!writer.write(head.data(), head.size()) ||
            !copyData(source, start, end, writer))
          return false;

        if (!source.isUnchanged()) {
          changed = true;
          errno = EIO;
          return false;
        }

        return writer.write(tail.data(), tail.size());
      });

  if (!replaced)
    error = changed ? Changed : platform::getErrorMessage(errno);

  return replaced;
}

// The end of the authentication table and of what its entries point to.
uint64_t getUsedEnd(const std::vector<AuthEntry> &entries) {
  uint64_t end = getAuthTableEnd(entries.size());

  for (const AuthEntry &entry : entries) {
    if (entry.length)
      end = std::max(end, entry.offset + entry.length);
  }

  return end;
}

bool writeEncryptedSignature(const std::string &path,
                             const FileSource &source, const Image &image,
                             const util::Bytes &signature, std::string &error,
                             const std::function<bool(int step)> &onStep) {
  util::Bytes header;
  std::vector<AuthEntry> entries;

  if (!makeEncryptedHeader(source, image, signature, header, error, &entries))
    return false;

  util::Bytes old(header.size());

  if (!source.read(0, old.data(), old.size()) || !source.isUnchanged()) {
    error = Changed;
    return false;
  }

  if (header == old)
    return true;

  // The contents of the new table lie behind it without gaps.
  const uint64_t tableEnd = getAuthTableEnd(entries.size());
  const uint64_t newEnd = getUsedEnd(entries);
  const uint64_t stage = std::max(newEnd, getUsedEnd(image.entries));
  const uint64_t length = newEnd - tableEnd;
  platform::FileUpdater file;

  if (tableEnd > SectorSize || stage > header.size() ||
      length > header.size() - stage || !file.open(util::getRealPath(path)))
    return replaceImage(path, source, header, image.dataStart,
                        source.getSize(), util::Bytes(), error);

  // The table that points into the free space.
  std::vector<AuthEntry> staged = entries;

  for (AuthEntry &entry : staged)
    entry.offset += stage - tableEnd;

  const util::Bytes stagedTable = encodeAuthTable(staged);
  const util::Bytes table = encodeAuthTable(entries);
  const util::Bytes zeros(header.size() - static_cast<size_t>(newEnd), 0);
  const platform::SignalBlock block;
  int step = 0;
  bool stopped = false;
  // Each step is on the disk before the next one starts.
  const auto write = [&](uint64_t offset, const uint8_t *data, size_t size) {
    if (!file.write(offset, data, size) || !file.sync())
      return false;

    stopped = onStep && !onStep(++step);
    return !stopped;
  };
  const uint8_t *contents = header.data() + tableEnd;
  const size_t size = static_cast<size_t>(length);

  if (file.sync() && write(stage, contents, size) &&
      write(EncryptedHeaderSize, stagedTable.data(), stagedTable.size()) &&
      write(tableEnd, contents, size) &&
      write(EncryptedHeaderSize, table.data(), table.size()) &&
      write(newEnd, zeros.data(), zeros.size()))
    return true;

  error = stopped ? "stopped" : platform::getErrorMessage(errno);
  return false;
}

} // unnamed namespace

bool writeSignature(const std::string &path, const FileSource &source,
                    const Image &image, const util::Bytes &signature,
                    std::string &error,
                    const std::function<bool(int step)> &onStep) {
  if (image.encrypted)
    return writeEncryptedSignature(path, source, image, signature, error,
                                   onStep);

  const std::string target = util::getRealPath(path);
  const uint64_t oldSize = source.getSize();
  // The new end: the signature and the trailer.
  util::Bytes end = signature;
  const util::Bytes trailer = makeTrailer(image, signature.size());
  end.insert(end.end(), trailer.begin(), trailer.end());
  const uint64_t newSize = image.dataEnd + end.size();
  platform::FileUpdater file;

  if (oldSize - image.dataEnd > MaximumOldEnd || !file.open(target))
    return replaceImage(path, source, util::Bytes(), 0, image.dataEnd, end,
                        error);

  util::Bytes oldEnd(static_cast<size_t>(oldSize - image.dataEnd));

  if (!source.read(image.dataEnd, oldEnd.data(), oldEnd.size()) ||
      !source.isUnchanged()) {
    error = Changed;
    return false;
  }

  const uint64_t rescue =
      (std::max(oldSize, newSize) + Alignment - 1) / Alignment * Alignment;
  const platform::SignalBlock block;
  int step = 0;
  bool stopped = false;
  const auto done = [&]() {
    stopped = onStep && !onStep(++step);
    return !stopped;
  };
  const auto fail = [&](bool restore) {
    error = stopped ? "stopped" : platform::getErrorMessage(errno);

    // The old end first: until the file is cut, the trailer at its end makes
    // it an image.
    if ((restore && !file.write(image.dataEnd, oldEnd.data(), oldEnd.size())) ||
        !file.resize(oldSize) || !file.sync())
      error += "; the image is left without a signature";

    return false;
  };

  // Data that is not yet on the disk goes there first, so that the steps
  // below wait for nothing else.
  if (!file.sync()) {
    error = platform::getErrorMessage(errno);
    return false;
  }

  if (!file.write(rescue, image.repSpecific.data(),
                  image.repSpecific.size()) ||
      !file.sync() || !done())
    return fail(false);

  // Apple's codesign refuses an image whose trailer has no signature while
  // the magic of one is behind the data. The magic is therefore removed here
  // and written last.
  util::Bytes body = end;
  std::fill(body.begin(), body.begin() + MagicSize, 0);

  if ((image.signatureSize &&
       !file.write(image.dataEnd, body.data(), MagicSize)) ||
      !done())
    return fail(true);

  if (!file.write(image.dataEnd, body.data(), body.size()) || !file.sync() ||
      !done())
    return fail(true);

  if (!file.write(image.dataEnd, end.data(), MagicSize) || !done())
    return fail(true);

  if (!file.resize(newSize) || !file.sync() || !done())
    return fail(true);

  return true;
}

} // namespace dmg
