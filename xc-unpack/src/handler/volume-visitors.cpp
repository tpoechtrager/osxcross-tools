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

#include "common/base/platform/directory.h"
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

class Extracter::Content : public unpack::FileContent {
public:
  Content(const image::Volume &volume, const image::VolumeEntry &entry)
      : entry(entry), volume(volume) {}

  bool read(uint64_t offset, uint8_t *buffer, size_t size,
            std::string &error) override {
    return volume.readFile(entry, offset, buffer, size, error);
  }

  size_t getMemory() const override {
    return sizeof(*this) + entry.path.size() + entry.inlineData.size() +
           entry.unreadable.size() + entry.rsrcData.size() +
           (entry.extents.size() + entry.rsrcExtents.size()) *
               sizeof(image::VolumeExtent) +
           (entry.hashes.ranges.size() + entry.rsrcHashes.ranges.size()) *
               sizeof(image::DataHashes::Range) +
           entry.hashes.digests.size() + entry.rsrcHashes.digests.size();
  }

  const image::VolumeEntry entry;

private:
  const image::Volume &volume;
};

Extracter::Extracter(const image::Volume &volume,
                     unpack::Extractor &extractor, unsigned threads)
    : volume(volume), extractor(extractor), failed(false),
      unsupported(false) {
  extractor.startThreads(threads);
}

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

  if (x.type == unpack::Entry::DIRECTORY)
    return result(extractor.makeDirectory(x, error));

  if (x.type == unpack::Entry::SYMLINK) {
    if (!volume.readLink(e, x.link, error)) {
      unsupported = needsLzfse(e);
      return stop();
    }

    return result(extractor.makeSymlink(x, error));
  }

  if (e.linkInode != 0 &&
      (x.mode & 0400 & ~platform::getUmask()) != 0) {
    const std::map<uint64_t, Source>::const_iterator it =
        sources.find(e.linkInode);

    if (it == sources.end()) {
      // The map takes memory of the same kind as the hard link records of
      // the other formats.
      if (!extractor.planLink(e.path, error))
        return stop();

      Source &source = sources[e.linkInode];
      source.path = e.path;
      source.size = e.size;
      source.mode = x.mode;
      source.mtime = x.mtime;
    } else if (it->second.size == e.size && it->second.mode == x.mode &&
               it->second.mtime == x.mtime) {
      return result(extractor.makeHardLink(it->second.path, x, error));
    }
  }

  return result(
      extractor.writeFile(x, std::make_shared<Content>(volume, e), error));
}

void Extracter::finish() {
  if (!failed)
    result(extractor.settle(error));
}

image::VolumeVisitor::Action Extracter::stop() {
  failed = true;

  // What the earlier entries fail with comes first.
  if (!extractor.settle(error)) {
    unsupported = false;
    result(false);
  }

  return STOP;
}

image::VolumeVisitor::Action Extracter::result(bool written) {
  if (written)
    return CONTINUE;

  const Content *const content =
      static_cast<const Content *>(extractor.getUnreadable());

  if (content != nullptr)
    unsupported = needsLzfse(content->entry);

  failed = true;
  return STOP;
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
