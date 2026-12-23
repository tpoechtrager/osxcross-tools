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

// What the workers may hold for each thread: the jobs that wait to be written
// and the bytes of their content.
const size_t JobsPerThread = 16;
const size_t BytesPerThread = 8u << 20;
// A job collects small entries, so that the threads hand over less often.
const size_t ItemsPerJob = 32;
const size_t BytesPerJob = 512u << 10;

} // unnamed namespace

// One piece of an entry: the start of it, at most PieceSize bytes of the
// content of a file, or both.
struct Extracter::Item {
  Item() : begin(false), end(false), offset(0), size(0), ok(true) {}

  // Reads what the entry needs.
  void read(const image::Volume &volume) {
    if (begin && header.type == unpack::Entry::SYMLINK) {
      ok = volume.readLink(*entry, header.link, reason);
    } else if (size != 0) {
      data.resize(size);
      ok = volume.readFile(*entry, offset, data.data(), size, reason);
    }
  }

  std::shared_ptr<const image::VolumeEntry> entry;
  unpack::Entry header;
  // If not empty, the entry is a hard link of the file with this path.
  std::string linkSource;
  bool begin; // the first piece of the entry
  bool end;   // the last one
  uint64_t offset;
  size_t size;
  std::vector<uint8_t> data;
  bool ok;
  std::string reason;
};

class Extracter::Job : public util::OrderedJob {
public:
  explicit Job(const image::Volume &volume) : volume(volume), bytes(0) {}

  // Runs on a worker, or on the writing thread if there are none.
  void run() override {
    for (Item &item : items)
      item.read(volume);
  }

  const image::Volume &volume;
  std::vector<Item> items;
  size_t bytes; // of the content that the items read
};

Extracter::Extracter(const image::Volume &volume,
                     unpack::Extractor &extractor, unsigned threads)
    : volume(volume), extractor(extractor), failed(false), unsupported(false),
      maxJobs(static_cast<size_t>(threads) * JobsPerThread),
      maxBytes(static_cast<size_t>(threads) * BytesPerThread),
      pendingJobs(0), pendingBytes(0) {
  if (threads > 1) {
    pool.reset(new util::OrderedPool(threads, maxJobs));

    // No thread could be started: read in this thread.
    if (pool->getThreadCount() == 0)
      pool.reset();
  }
}

Extracter::~Extracter() {}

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
  std::string reason;

  if (!extractor.scan(x, selected, reason)) {
    // What the earlier entries fail with comes first.
    finish();

    if (!failed)
      error = reason;

    return stop();
  }

  if (!selected)
    return CONTINUE;

  std::shared_ptr<const image::VolumeEntry> copy;

  if (x.type != unpack::Entry::DIRECTORY)
    copy = std::make_shared<image::VolumeEntry>(e);

  if (x.type == unpack::Entry::FILE && e.linkInode != 0 &&
      (x.mode & 0400 & ~platform::getUmask()) != 0) {
    const std::map<uint64_t, Source>::const_iterator it =
        sources.find(e.linkInode);

    if (it == sources.end()) {
      // The map takes memory of the same kind as the hard link records of
      // the other formats.
      if (!extractor.planLink(e.path, reason)) {
        finish();

        if (!failed)
          error = reason;

        return stop();
      }

      Source &source = sources[e.linkInode];
      source.path = e.path;
      source.size = e.size;
      source.mode = x.mode;
      source.mtime = x.mtime;
    } else if (it->second.size == e.size && it->second.mode == x.mode &&
               it->second.mtime == x.mtime) {
      // The link has nothing to read.
      Item item;
      item.header = x;
      item.linkSource = it->second.path;
      return add(std::move(item)) ? CONTINUE : stop();
    }
  }

  const uint64_t content = x.type == unpack::Entry::FILE ? e.size : 0;
  uint64_t offset = 0;

  do {
    Item item;
    item.entry = copy;
    item.header = x;
    item.begin = offset == 0;
    item.offset = offset;
    item.size = static_cast<size_t>(
        std::min<uint64_t>(PieceSize, content - offset));
    offset += item.size;
    item.end = offset == content;

    if (!add(std::move(item)))
      return stop();
  } while (offset < content);

  return CONTINUE;
}

void Extracter::finish() {
  if (!failed && batch && !submit())
    failed = true;

  while (!failed && pendingJobs != 0) {
    if (!writeNext())
      failed = true;
  }
}

image::VolumeVisitor::Action Extracter::stop() {
  failed = true;
  return STOP;
}

bool Extracter::add(Item &&item) {
  if (!pool) {
    item.read(volume);
    return write(item);
  }

  if (!batch)
    batch.reset(new Job(volume));

  batch->bytes += item.size;
  batch->items.push_back(std::move(item));
  return (batch->items.size() < ItemsPerJob && batch->bytes < BytesPerJob) ||
         submit();
}

bool Extracter::submit() {
  while (pendingJobs >= maxJobs ||
         (pendingJobs != 0 && pendingBytes + batch->bytes > maxBytes)) {
    if (!writeNext())
      return false;
  }

  const size_t bytes = batch->bytes;

  if (!pool->submit(std::move(batch))) {
    error = "internal error: cannot queue an entry";
    return false;
  }

  pendingJobs++;
  pendingBytes += bytes;
  return true;
}

bool Extracter::writeNext() {
  const std::unique_ptr<util::OrderedJob> next = pool->take();

  if (!next) {
    error = "internal error: a queued entry is missing";
    return false;
  }

  Job &job = static_cast<Job &>(*next);
  pendingJobs--;
  pendingBytes -= job.bytes;
  return write(job);
}

bool Extracter::write(Job &job) {
  for (Item &item : job.items) {
    if (!write(item))
      return false;
  }

  return true;
}

bool Extracter::write(Item &item) {
  if (!item.linkSource.empty())
    return extractor.makeHardLink(item.linkSource, item.header, error);

  if (item.header.type == unpack::Entry::DIRECTORY)
    return extractor.makeDirectory(item.header, error);

  if (item.header.type == unpack::Entry::SYMLINK) {
    if (!item.ok) {
      unsupported = needsLzfse(*item.entry);
      error = item.reason;
      return false;
    }

    return extractor.makeSymlink(item.header, error);
  }

  if (item.begin && !extractor.beginFile(item.header, true,
                                         std::vector<unpack::Entry>(), error))
    return false;

  if (!item.ok) {
    unsupported = needsLzfse(*item.entry);
    error = "cannot read '" + util::escape(item.header.path) +
            "': " + item.reason;
    return false;
  }

  if (item.size != 0 &&
      !extractor.write(item.data.data(), item.size, error))
    return false;

  return !item.end || extractor.endFile(error);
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
