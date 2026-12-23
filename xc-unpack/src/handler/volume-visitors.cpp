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
 *  exception for OpenSSL; see xc-unpack/COPYING.                      *
 ***********************************************************************/

#include "handler/volume-visitors.h"

#include <algorithm>
#include <memory>
#include <vector>

#include "common/base/util/text.h"
#include "common/crypto/crypto.h"
#include "common/formats/compress/lzfse.h"
#include "handler/stream.h"

namespace handler {

namespace {

unsigned long long big(uint64_t value) {
  return static_cast<unsigned long long>(value);
}

bool needsLzfse(const image::VolumeEntry &entry) {
  return (entry.compression == 11 || entry.compression == 12) &&
         !compress::lzfseAvailable();
}

} // unnamed namespace

image::VolumeVisitor::Action Lister::entry(const image::VolumeEntry &e) {
  static const char *const Types[] = {"file", "dir", "symlink", "other"};
  static const char *const Storage[] = {"plain", "decmpfs-attr",
                                        "decmpfs-rsrc", "unsupported"};
  std::string extra;
  std::string error;

  if (e.type == image::VolumeEntry::SYMLINK) {
    if (!volume.readLink(e, extra, error)) {
      extra = "ERROR " + error;
      failed = true;
    }
  } else if (context.request.hash && e.type == image::VolumeEntry::FILE) {
    std::unique_ptr<crypto::Hasher> sha =
        crypto::getBackend().createHasher(crypto::SHA1);
    std::vector<uint8_t> buffer(PieceSize);

    for (uint64_t pos = 0; pos < e.size;) {
      const size_t part = static_cast<size_t>(
          std::min<uint64_t>(buffer.size(), e.size - pos));

      if (!volume.readFile(e, pos, buffer.data(), part, error)) {
        extra = "ERROR " + error;
        failed = true;
        break;
      }

      sha->update(buffer.data(), part);
      pos += part;
    }

    if (extra.empty()) {
      uint8_t digest[20];
      sha->finish(digest);
      static const char Digits[] = "0123456789abcdef";

      for (size_t i = 0; i < sizeof(digest); i++) {
        extra += Digits[digest[i] >> 4];
        extra += Digits[digest[i] & 15];
      }
    }
  }

  const bool raw = context.request.raw;
  const bool ok = context.output.print(
      "%s\t%s\t%o\t%u\t%u\t%lld\t%llu\t%llu\t%s\t%s\n",
      (raw ? e.path : util::escape(e.path)).c_str(), Types[e.type],
      e.mode, e.uid, e.gid, static_cast<long long>(e.mtime), big(e.size),
      big(e.linkInode), Storage[e.storage],
      (raw || extra.compare(0, 5, "ERROR") == 0 ? extra : util::escape(extra))
          .c_str());

  if (!ok) {
    writeFailed = true;
    return STOP;
  }

  return CONTINUE;
}

image::VolumeVisitor::Action Catter::entry(const image::VolumeEntry &e) {
  if (normalizePath(e.path) != wanted)
    return CONTINUE;

  found = true;

  if (e.type == image::VolumeEntry::DIRECTORY) {
    context.error = "'" + e.path + "' is a directory";
    failed = true;
  } else if (e.type == image::VolumeEntry::SYMLINK) {
    std::string target;

    if (!volume.readLink(e, target, context.error)) {
      context.unsupportedCompression = needsLzfse(e);
      failed = true;
    } else {
      target += "\n";

      if (!context.output.write(
              reinterpret_cast<const uint8_t *>(target.data()),
              target.size())) {
        context.error = "cannot write the output";
        failed = true;
      }
    }
  } else if (e.type == image::VolumeEntry::OTHER) {
    context.error = "'" + e.path + "' is not a regular file";
    failed = true;
  } else {
    std::vector<uint8_t> buffer(PieceSize);

    for (uint64_t pos = 0; pos < e.size;) {
      const size_t part = static_cast<size_t>(
          std::min<uint64_t>(buffer.size(), e.size - pos));

      if (!volume.readFile(e, pos, buffer.data(), part, context.error)) {
        context.unsupportedCompression = needsLzfse(e);
        failed = true;
        break;
      }

      if (!context.output.write(buffer.data(), part)) {
        context.error = "cannot write the output";
        failed = true;
        break;
      }

      pos += part;
    }
  }

  return STOP;
}

image::VolumeVisitor::Action Extracter::entry(const image::VolumeEntry &e) {
  unpack::Entry x;
  x.path = e.path;
  x.hasMode = x.hasMtime = true;
  x.mode = e.mode & 07777;
  x.mtime = e.mtime;

  switch (e.type) {
  case image::VolumeEntry::DIRECTORY:
    x.type = unpack::Entry::DIRECTORY;
    break;
  case image::VolumeEntry::SYMLINK:
    x.type = unpack::Entry::SYMLINK;
    break;
  case image::VolumeEntry::FILE:
    x.type = unpack::Entry::FILE;
    x.size = e.size;
    break;
  default:
    x.type = unpack::Entry::OTHER;
    x.kind = "a special file";
    break;
  }

  bool selected = false;

  if (!extractor.scan(x, selected, error))
    return stop();

  if (!selected)
    return CONTINUE;

  if (x.type == unpack::Entry::DIRECTORY) {
    if (!extractor.makeDirectory(x, error))
      return stop();
  } else if (x.type == unpack::Entry::SYMLINK) {
    if (!volume.readLink(e, x.link, error)) {
      unsupported = needsLzfse(e);
      return stop();
    }

    if (!extractor.makeSymlink(x, error))
      return stop();
  } else if (!writeFile(e, x)) {
    return stop();
  }

  return CONTINUE;
}

image::VolumeVisitor::Action Extracter::stop() {
  failed = true;
  return STOP;
}

bool Extracter::writeFile(const image::VolumeEntry &e,
                          const unpack::Entry &x) {
  if (!extractor.beginFile(x, true, std::vector<unpack::Entry>(), error))
    return false;

  std::vector<uint8_t> buffer(PieceSize);

  for (uint64_t pos = 0; pos < e.size;) {
    const size_t part = static_cast<size_t>(
        std::min<uint64_t>(buffer.size(), e.size - pos));
    std::string reason;

    if (!volume.readFile(e, pos, buffer.data(), part, reason)) {
      unsupported = needsLzfse(e);
      error = "cannot read '" + util::escape(e.path) + "': " + reason;
      return false;
    }

    if (!extractor.write(buffer.data(), part, error))
      return false;

    pos += part;
  }

  return extractor.endFile(error);
}

image::VolumeVisitor::Action Finder::entry(const image::VolumeEntry &e) {
  if (normalizePath(e.path) != wanted)
    return CONTINUE;

  found = true;
  std::vector<uint8_t> buffer(PieceSize);

  for (uint64_t pos = 0; pos < e.rsrcSize;) {
    const size_t part = static_cast<size_t>(
        std::min<uint64_t>(buffer.size(), e.rsrcSize - pos));

    if (!volume.readResourceFork(e, pos, buffer.data(), part, context.error)) {
      failed = true;
      break;
    }

    if (!context.output.write(buffer.data(), part)) {
      context.error = "cannot write the output";
      failed = true;
      break;
    }

    pos += part;
  }

  return STOP;
}

} // namespace handler
