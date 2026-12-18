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
 *  exception for OpenSSL; see xc-sdk-gen/COPYING.                     *
 ***********************************************************************/

#include "extract/extractor.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <map>
#include <memory>
#include <set>

#include "archive/cpio.h"
#include "common/util/file.h"
#include "compress/xz.h"
#include "extract/block-pool.h"
#include "extract/output.h"
#include "extract/thread-budget.h"
#include "sdk/additions.h"
#include "sdk/path.h"

namespace extract {

namespace {

// One tarball and what is needed to decide what goes into it.
struct Target {
  Target() : directory(0), rootTime(0) {}

  const OutputPlan *plan;
  size_t directory;
  std::unique_ptr<OutputFile> file;
  sdk::Additions additions;
  // The paths that the toolchain provides: an entry of the SDK with one of
  // these paths is left out.
  std::set<std::string> replaced;
  // The directories that must exist. Those that the SDK has were seen.
  std::set<std::string> wanted;
  std::set<std::string> seen;
  int64_t rootTime;
};

// A tarball that an entry is written to, and the entry.
struct Destination {
  Target *target;
  std::string rest;
};

class Router : public archive::CpioHandler {
public:
  Router(std::vector<std::unique_ptr<Target> > &targets, const Index &index,
         const std::string &app, const ExtractOptions &options)
      : targets(targets), index(index), app(app), options(options),
        open(false), symlink(false), failed(false),
        byDirectory(index.directories.size(), nullptr) {
    for (size_t i = 0; i < targets.size(); i++) {
      const OutputPlan &plan = *targets[i]->plan;
      routes[plan.platform + '\0' + index.directories[plan.directory].name] =
          i;
      byDirectory[plan.directory] = targets[i].get();
    }
  }

  Action entry(const archive::CpioEntry &e) override;
  bool data(const archive::CpioEntry &e, const uint8_t *bytes,
            size_t size) override;
  bool entryEnd(const archive::CpioEntry &e) override;

  // True if no entry whose data is wanted is half read.
  bool idle() const { return !open && !symlink; }

  bool hasFailed() const { return failed; }
  const std::string &message() const { return error; }

  // The additions of the toolchain and the directories that are missing.
  bool finishTarget(Target &target);

private:
  struct Active {
    Target *target;
    archive::TarEntry entry;
    // A tarball has one open entry at a time, so the second path of a file
    // in one tarball is written after the data is complete, from a copy.
    bool deferred;
  };

  archive::TarEntry tarEntry(const Target &target, const std::string &rest,
                             const archive::CpioEntry &e) const;
  void normalize(archive::TarEntry &entry, int64_t mtime) const;
  bool fail(const std::string &text) {
    if (!failed)
      error = text;

    failed = true;
    return false;
  }

  std::vector<std::unique_ptr<Target> > &targets;
  const Index &index;
  std::string app;
  const ExtractOptions &options;
  std::map<std::string, size_t> routes;
  bool open;    // tar entries with data are open
  bool symlink; // the target of a symbolic link is being read
  std::vector<Active> active;
  std::string linkText;
  bool failed;
  std::string error;
  std::vector<Target *> byDirectory;
  std::vector<uint8_t> held;
};

// Mode, owner and time of an entry as the tarball gets them.
void Router::normalize(archive::TarEntry &entry, int64_t mtime) const {
  if (!options.reproducible) {
    entry.mtime = mtime;
    return;
  }

  bool executable = (entry.mode & 0111) != 0;
  entry.uid = 0;
  entry.gid = 0;
  entry.user.clear();
  entry.group.clear();

  if (entry.type == archive::TarEntry::DIRECTORY ||
      entry.type == archive::TarEntry::SYMLINK || executable)
    entry.mode = 0755;
  else
    entry.mode = 0644;

  int64_t limit = options.hasSourceDateEpoch ? options.sourceDateEpoch
                                             : ReproducibleTime;
  // Without SOURCE_DATE_EPOCH, all entries have the one time; with it, none
  // is later.
  entry.mtime = options.hasSourceDateEpoch ? std::min(mtime, limit) : limit;
}

archive::TarEntry Router::tarEntry(const Target &target,
                                   const std::string &rest,
                                   const archive::CpioEntry &e) const {
  archive::TarEntry entry;
  entry.path = rest.empty() ? target.plan->name
                            : target.plan->name + "/" + rest;
  entry.mode = e.mode & 07777;
  entry.uid = e.uid;
  entry.gid = e.gid;
  entry.size = e.size;
  entry.type = e.isDirectory() ? archive::TarEntry::DIRECTORY
                               : e.isSymlink() ? archive::TarEntry::SYMLINK
                                               : archive::TarEntry::FILE;
  normalize(entry, static_cast<int64_t>(e.mtime));
  return entry;
}

archive::CpioHandler::Action Router::entry(const archive::CpioEntry &e) {
  open = false;
  symlink = false;
  active.clear();

  if (failed)
    return STOP;

  if (!e.isDirectory() && !e.isRegular() && !e.isSymlink())
    return SKIP_DATA;

  // The tarballs that the entry goes to: the SDK that it is in, and the
  // SDKs of hard links for which this entry has the data.
  std::vector<Destination> destinations;
  const sdk::Location location = sdk::classify(e.name);

  if (location.kind == sdk::Location::SDK_ENTRY && location.app == app &&
      !index.linkMembers.count(e.headerOffset)) {
    auto it = routes.find(location.platform + '\0' + location.sdk);

    if (it != routes.end()) {
      Target &target = *targets[it->second];

      if (!location.rest.empty() || e.isDirectory()) {
        Destination destination;
        destination.target = &target;
        destination.rest = location.rest;
        destinations.push_back(destination);

        // The time of the SDK directory is used for directories that the
        // tarball adds.
        if (location.rest.empty())
          target.rootTime = static_cast<int64_t>(e.mtime);
      }
    }
  }

  if (e.isRegular()) {
    auto links = index.linkTargets.find(e.headerOffset);

    if (links != index.linkTargets.end()) {
      for (const LinkTarget &link : links->second) {
        Destination destination;
        destination.target = byDirectory[link.directory];
        destination.rest = link.rest;

        if (destination.target != nullptr)
          destinations.push_back(destination);
      }
    }
  }

  std::string error;

  for (const Destination &destination : destinations) {
    Target &target = *destination.target;
    const std::string &rest = destination.rest;

    if (e.isDirectory()) {
      if (target.wanted.count(rest))
        target.seen.insert(rest);
    } else if (target.replaced.count(rest)) {
      // The toolchain has a file with this path, which wins.
      continue;
    }

    Active entry;
    entry.target = &target;
    entry.entry = tarEntry(target, rest, e);
    entry.deferred = false;

    for (const Active &other : active) {
      if (other.target == &target)
        entry.deferred = true;
    }

    active.push_back(entry);
  }

  if (active.empty())
    return SKIP_DATA;

  held.clear();

  if (e.isSymlink()) {
    // The target of the link is the data of the entry; the tar header needs
    // it first.
    linkText.clear();
    symlink = true;
    return READ_DATA;
  }

  for (Active &item : active) {
    if (!item.deferred && !item.target->file->tar().begin(item.entry, error)) {
      fail(error);
      return STOP;
    }
  }

  open = true;
  return e.isRegular() && e.size != 0 ? READ_DATA : SKIP_DATA;
}

bool Router::data(const archive::CpioEntry &, const uint8_t *bytes,
                  size_t size) {
  if (symlink) {
    linkText.append(reinterpret_cast<const char *>(bytes), size);
    return true;
  }

  std::string error;
  bool keep = false;

  for (Active &item : active) {
    if (item.deferred)
      keep = true;
    else if (!item.target->file->tar().write(bytes, size, error))
      return fail(error);
  }

  if (keep)
    held.insert(held.end(), bytes, bytes + size);

  return true;
}

bool Router::entryEnd(const archive::CpioEntry &) {
  std::string error;

  if (symlink) {
    symlink = false;

    for (Active &item : active) {
      item.entry.link = linkText;

      if (!item.target->file->tar().begin(item.entry, error) ||
          !item.target->file->tar().end(error))
        return fail(error);
    }

    return true;
  }

  if (open) {
    open = false;

    for (Active &item : active) {
      if (!item.deferred && !item.target->file->tar().end(error))
        return fail(error);
    }

    for (Active &item : active) {
      archive::TarWriter &tar = item.target->file->tar();

      if (item.deferred &&
          (!tar.begin(item.entry, error) ||
           (!held.empty() && !tar.write(held.data(), held.size(), error)) ||
           !tar.end(error)))
        return fail(error);
    }

    held.clear();
  }

  return true;
}

// Adds what the toolchain gives to an SDK: the directories that gen_
// sdk_package.sh makes, and the files and directories that it copies.
bool Router::finishTarget(Target &target) {
  std::string error;
  archive::TarWriter &tar = target.file->tar();
  std::set<std::string> made;

  // A directory, and the ones above it that are not there yet.
  auto makeDirectory = [&](const std::string &path, const archive::TarEntry *
                                                        from) -> bool {
    std::vector<std::string> chain = sdk::parentDirectories(path);
    chain.push_back(path);

    for (const std::string &dir : chain) {
      if (target.seen.count(dir) || made.count(dir))
        continue;

      archive::TarEntry entry;
      entry.type = archive::TarEntry::DIRECTORY;
      entry.path = target.plan->name + "/" + dir;
      entry.mode = 0755;

      if (from && dir == path) {
        entry = *from;
        entry.path = target.plan->name + "/" + dir;
      }

      normalize(entry, from && dir == path ? entry.mtime : target.rootTime);
      made.insert(dir);

      if (!tar.begin(entry, error) || !tar.end(error))
        return fail(error);
    }

    return true;
  };

  for (const std::string &dir : target.additions.directories) {
    if (!makeDirectory(dir, nullptr))
      return false;
  }

  for (const sdk::Addition &addition : target.additions.items) {
    const sdk::ToolchainEntry &source = *addition.entry;
    archive::TarEntry entry;
    entry.mode = source.mode;
    entry.uid = source.uid;
    entry.gid = source.gid;
    entry.path = target.plan->name + "/" + addition.target;

    if (source.type == sdk::ToolchainEntry::DIRECTORY) {
      // An existing directory of the SDK keeps its own mode, as cp does.
      entry.type = archive::TarEntry::DIRECTORY;
      entry.mtime = source.mtime;

      if (!makeDirectory(addition.target, &entry))
        return false;

      continue;
    }

    for (const std::string &parent : sdk::parentDirectories(addition.target)) {
      if (!makeDirectory(parent, nullptr))
        return false;
    }

    entry.mtime = source.mtime;

    if (source.type == sdk::ToolchainEntry::SYMLINK) {
      entry.type = archive::TarEntry::SYMLINK;
      entry.link = source.link;
    } else {
      entry.type = archive::TarEntry::FILE;
      entry.size = source.data.size();
    }

    normalize(entry, source.mtime);

    if (!tar.begin(entry, error))
      return fail(error);

    if (source.type == sdk::ToolchainEntry::FILE &&
        !source.data.empty() &&
        !tar.write(source.data.data(), source.data.size(), error))
      return fail(error);

    if (!tar.end(error))
      return fail(error);
  }

  return true;
}

class ExtractConsumer : public ChunkConsumer {
public:
  ExtractConsumer(const Index &index, Router &router,
                  const std::vector<ChunkRun> &runs, bool fullScan,
                  Reporter *reporter, size_t totalChunks)
      : index(index), router(router), runs(runs), fullScan(fullScan),
        reporter(reporter), totalChunks(totalChunks), doneChunks(0),
        decodedBytes(0), started(std::chrono::steady_clock::now()),
        reader(router), skip(0) {}

  bool beginRun(size_t run, std::string &error) override {
    const size_t first = runs[run].first;
    uint64_t start = 0;

    if (!fullScan) {
      start = index.firstHeader[first];

      if (start == NoHeader) {
        error = "no cpio header starts in a chunk that was selected";
        return false;
      }
    }

    skip = static_cast<size_t>(start - index.chunks[first].start);
    reader.start(start);
    return true;
  }

  bool chunk(size_t, size_t, const std::vector<uint8_t> &data,
             std::string &error) override {
    doneChunks++;
    decodedBytes += data.size();
    showProgress();

    if (!reader.feed(data.data() + skip, data.size() - skip, error))
      return false;

    skip = 0;
    return !router.hasFailed() || fail(error);
  }

  bool endRun(size_t, std::string &error) override {
    if (router.hasFailed())
      return fail(error);

    if (!router.idle()) {
      error = "an entry was cut off by chunks that were skipped";
      return false;
    }

    if (fullScan && !reader.finished() && !reader.stopped()) {
      error = "the cpio archive in the Content has no end";
      return false;
    }

    return true;
  }

private:
  bool fail(std::string &error) {
    error = router.message();
    return false;
  }

  // The progress line, at most ten times a second.
  void showProgress() {
    if (reporter == nullptr || !reporter->hasProgressLine())
      return;

    const std::chrono::steady_clock::time_point now =
        std::chrono::steady_clock::now();

    // The first chunk shows the line at once.
    if (doneChunks > 1 && now - lastShown < std::chrono::milliseconds(100))
      return;

    lastShown = now;
    const double elapsed =
        std::chrono::duration<double>(now - started).count();
    char text[128];
    snprintf(text, sizeof(text), "  Extracting: %u%% (%llu of %llu chunks), "
                                 "%s/s",
             static_cast<unsigned>(totalChunks == 0
                                       ? 100
                                       : doneChunks * 100 / totalChunks),
             static_cast<unsigned long long>(doneChunks),
             static_cast<unsigned long long>(totalChunks),
             formatBytes(elapsed > 0
                             ? static_cast<uint64_t>(decodedBytes / elapsed)
                             : 0).c_str());
    reporter->progress(text);
  }

  const Index &index;
  Router &router;
  const std::vector<ChunkRun> &runs;
  bool fullScan;
  Reporter *reporter;
  uint64_t totalChunks;
  uint64_t doneChunks;
  uint64_t decodedBytes;
  std::chrono::steady_clock::time_point started;
  std::chrono::steady_clock::time_point lastShown;
  archive::CpioReader reader;
  size_t skip;
};

// Writes all tarballs in one pass over the chunks. The tarballs are encoded
// by 'pool'; if this fails, the pool is aborted before the files are closed,
// so that the queued blocks are not compressed for nothing.
bool extractAll(const archive::Source &content, const Index &index,
                const Plan &plan, const ExtractOptions &options,
                ThreadBudget &budget, BlockPool &pool, ChunkStats &stats,
                std::vector<std::string> &created, std::string &error) {
  std::vector<std::unique_ptr<Target> > targets;
  std::vector<sdk::ToolchainEntry> toolchain;

  for (const ToolchainItem &item : index.toolchain) {
    if (item.app == plan.app)
      toolchain.push_back(item.entry);
  }

  uint64_t wanted = 0;

  for (const OutputPlan &output : plan.outputs)
    wanted |= 1ull << output.directory;

  for (const OutputPlan &output : plan.outputs) {
    std::unique_ptr<Target> target(new Target);
    target->plan = &output;
    target->directory = output.directory;
    target->additions =
        sdk::planAdditions(toolchain, output.libcxx, output.man);

    for (const sdk::Addition &addition : target->additions.items) {
      if (addition.entry->type != sdk::ToolchainEntry::DIRECTORY)
        target->replaced.insert(addition.target);
      else
        target->wanted.insert(addition.target);
    }

    for (const std::string &dir : target->additions.directories) {
      target->wanted.insert(dir);

      for (const std::string &parent : sdk::parentDirectories(dir))
        target->wanted.insert(parent);
    }

    for (const sdk::Addition &addition : target->additions.items) {
      for (const std::string &parent :
           sdk::parentDirectories(addition.target))
        target->wanted.insert(parent);
    }

    targets.push_back(std::move(target));
  }

  struct AbortOnFailure {
    explicit AbortOnFailure(BlockPool &pool) : pool(pool), ok(false) {}
    ~AbortOnFailure() {
      if (!ok)
        pool.abort();
    }

    BlockPool &pool;
    bool ok;
  } guard(pool);

  Router router(targets, index, plan.app, options);
  const size_t createdBefore = created.size();
  const size_t blockSize =
      static_cast<size_t>(compress::xzBlockSize(options.level));

  for (size_t i = 0; i < targets.size(); i++) {
    Target &target = *targets[i];
    target.file.reset(new OutputFile(pool, options.level, blockSize));
    const std::string path =
        util::joinPath(options.outputDir, target.plan->fileName);

    if (!target.file->open(path, error))
      return false;

    created.push_back(path);
  }

  std::vector<ChunkRun> runs;

  if (options.fullScan) {
    runs.push_back(ChunkRun(0, index.chunks.size() - 1));
  } else {
    for (size_t c = 0; c < index.chunks.size(); c++) {
      if ((index.masks[c] & wanted) == 0)
        continue;

      if (!runs.empty() && runs.back().last + 1 == c)
        runs.back().last = c;
      else
        runs.push_back(ChunkRun(c, c));
    }
  }

  size_t totalChunks = 0;

  for (const ChunkRun &run : runs)
    totalChunks += run.last - run.first + 1;

  Reporter *reporter = options.reporter;

  if (reporter != nullptr) {
    const uint64_t blockSize64 = blockSize;
    // The blocks that are being filled (one for each tarball), the two blocks
    // beyond the slots that wait for an encoder, and the index, and for each
    // slot: the state of an encoder, its block, and the decoded chunks that
    // belong to a slot (two of 16 MiB). Within 10% of what was measured with
    // Xcode 27.3.
    const uint64_t estimate =
        (targets.size() + 2) * blockSize64 + (60u << 20) +
        budget.slots() * (compress::xzEncoderMemory(options.level) +
                          blockSize64 + (32u << 20));
    reporter->line(VERBOSE,
                   "Threads: " + std::to_string(options.jobs) +
                       " (decoding the chunks and compressing the blocks "
                       "share " + std::to_string(budget.slots()) +
                       "), xz blocks of " +
                       std::to_string(blockSize64 >> 20) +
                       " MiB, memory: about " + formatBytes(estimate) +
                       " at most");
    reporter->line(DEBUG, "Chunk runs: " + std::to_string(runs.size()) +
                              ", chunks to decode: " +
                              std::to_string(totalChunks) + " of " +
                              std::to_string(index.chunks.size()));
  }

  ExtractConsumer consumer(index, router, runs, options.fullScan, reporter,
                           totalChunks);

  // Decoding takes a small part of the work, so half as many decoder threads
  // as slots are enough; each holds a decoded chunk of 16 MiB.
  const unsigned decoders = std::max(1u, budget.slots() / 2);

  if (!decodeChunks(content, index.chunks, runs, decoders, consumer, stats,
                    error, &budget))
    return false;

  for (size_t i = 0; i < targets.size(); i++) {
    if (!router.finishTarget(*targets[i])) {
      error = router.message();
      return false;
    }
  }

  // All last blocks go to the pool before the first wait.
  for (size_t i = 0; i < targets.size(); i++) {
    if (!targets[i]->file->flush(error))
      return false;
  }

  for (size_t i = 0; i < targets.size(); i++) {
    if (!targets[i]->file->finish(error))
      return false;

    if (reporter != nullptr) {
      const OutputFile &file = *targets[i]->file;
      const uint64_t before = file.tar().bytesWritten();
      const uint64_t entries = file.tar().entryCount();
      reporter->line(NORMAL, "Wrote " + created[createdBefore + i] + " (" +
                                 formatBytes(file.fileBytes()) + ", " +
                                 std::to_string(entries) + " entries)");
      char ratio[32];
      snprintf(ratio, sizeof(ratio), "%.1f%%",
               before == 0 ? 0.0 : 100.0 * file.fileBytes() / before);
      reporter->line(VERBOSE,
                     "  " + targets[i]->plan->fileName + ": " +
                         formatBytes(before) + " of tar data, compressed to " +
                         formatBytes(file.fileBytes()) + " (" + ratio + ")");
    }
  }

  guard.ok = true;
  return true;
}

} // unnamed namespace

bool extractSdks(const archive::Source &content, const Index &index,
                 const Plan &plan, const ExtractOptions &options,
                 ChunkStats &stats, std::vector<std::string> &created,
                 std::string &error) {
  if (!util::makeDirectories(options.outputDir)) {
    error = "cannot make the directory " + options.outputDir;
    return false;
  }

  if (compress::xzBlockSize(options.level) == 0) {
    error = "invalid compression level";
    return false;
  }

  // -j is the number of threads that decode or encode together. They share
  // the slots of one budget: the decoders of the chunks and the encoders of
  // the xz blocks of all tarballs, whichever has work. The thread that
  // checks the SHA-1 is one of the -j. Up to two more blocks than there are
  // slots wait for an encoder.
  const unsigned hashThreads = options.hashing && options.jobs > 1 ? 1 : 0;
  const unsigned slots = std::max(1u, options.jobs - hashThreads);
  ThreadBudget budget(slots);
  BlockPool pool(budget, slots, slots + 2);

  if (pool.getThreadCount() == 0) {
    error = "cannot start threads";
    return false;
  }

  return extractAll(content, index, plan, options, budget, pool, stats,
                    created, error);
}

} // namespace extract
