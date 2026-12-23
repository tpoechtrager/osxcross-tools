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

#ifndef XC_UNPACK_HANDLER_VOLUME_VISITORS_H
#define XC_UNPACK_HANDLER_VOLUME_VISITORS_H

// The commands "ls", "cat", "x" and "rsrc" on a file system volume, as
// visitors of its walk. They use image::Volume only, so every handler of an
// image with a volume can use them.

#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <string>

#include "common/base/util/ordered-pool.h"
#include "common/formats/extract/extractor.h"
#include "common/formats/image/volume.h"
#include "handler/handler.h"

namespace handler {

// "ls": one line for each entry, in the columns that the scripts of
// xc-sdk-gen parse (tests/scripts/compare-hfs.py).
class Lister : public image::VolumeVisitor {
public:
  Lister(Context &context, const image::Volume &volume)
      : context(context), volume(volume), failed(false), writeFailed(false) {}

  Action entry(const image::VolumeEntry &e) override;

  Context &context;
  const image::Volume &volume;
  // The content of some entry could not be read.
  bool failed;
  bool writeFailed;
};

// "cat <path>". 'failed' has the reason in context.error.
class Catter : public image::VolumeVisitor {
public:
  Catter(Context &context, const image::Volume &volume)
      : context(context), volume(volume), wanted(normalizePath(
                                              context.request.path)),
        found(false), failed(false) {}

  Action entry(const image::VolumeEntry &e) override;

  Context &context;
  const image::Volume &volume;
  std::string wanted;
  bool found;
  bool failed;
};

// "x": writes the entries. The first selected path of a file with hard links
// is written, the later ones become hard links to it.
//
// The thread that walks the volume also writes, in the order of the entries.
// With more than one thread, workers read and decode the content of the next
// entries into buffers while it does. The memory for the buffers is limited
// by the number of threads.
class Extracter : public image::VolumeVisitor {
public:
  // 'threads' is the number of workers; 1 reads in the writing thread and
  // starts none. The volume and the extractor must outlive the object.
  Extracter(const image::Volume &volume, unpack::Extractor &extractor,
            unsigned threads);
  // Ends the workers; what was not written yet is dropped.
  ~Extracter();

  Action entry(const image::VolumeEntry &e) override;

  // Writes the entries that are still queued. Call it after the walk, also
  // after one that failed: the error of an earlier entry comes first.
  void finish();

  const image::Volume &volume;
  unpack::Extractor &extractor;
  // 'error' has the reason; 'unsupported' is set for compressed data that
  // this build cannot read.
  bool failed;
  bool unsupported;
  std::string error;

private:
  struct Item;
  class Job;

  Action stop();
  // Adds the item to the batch and queues the batch when it is full. Without
  // workers each item is a batch that is read and written at once. False
  // after a failure.
  bool add(Item &&item);
  // Queues the batch; writes older ones first while the limits are reached.
  bool submit();
  bool writeNext();
  bool write(Job &job);
  bool write(Item &item);

  // The first path of a linked inode that was written, and what its later
  // links must agree with.
  struct Source {
    std::string path;
    uint64_t size;
    uint32_t mode;
    int64_t mtime;
  };

  size_t maxJobs;
  size_t maxBytes;
  size_t pendingJobs;
  size_t pendingBytes;
  std::unique_ptr<Job> batch; // not queued yet
  std::map<uint64_t, Source> sources; // by inode number
  // Last, so that the workers are joined first. Null without workers.
  std::unique_ptr<util::OrderedPool> pool;
};

// "rsrc": the raw resource fork of the file.
class Finder : public image::VolumeVisitor {
public:
  Finder(Context &context, const image::Volume &volume)
      : context(context), volume(volume), wanted(normalizePath(
                                              context.request.path)),
        found(false), failed(false) {}

  Action entry(const image::VolumeEntry &e) override;

  Context &context;
  const image::Volume &volume;
  std::string wanted;
  bool found;
  bool failed;
};

} // namespace handler

#endif // XC_UNPACK_HANDLER_VOLUME_VISITORS_H
