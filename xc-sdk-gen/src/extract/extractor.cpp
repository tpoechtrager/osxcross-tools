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
#include <map>
#include <memory>
#include <set>

#include "archive/cpio.h"
#include "common/util/file.h"
#include "extract/output.h"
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
                  const std::vector<ChunkRun> &runs, bool fullScan)
      : index(index), router(router), runs(runs), fullScan(fullScan),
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

  const Index &index;
  Router &router;
  const std::vector<ChunkRun> &runs;
  bool fullScan;
  archive::CpioReader reader;
  size_t skip;
};

} // unnamed namespace

std::vector<unsigned> splitThreads(const std::vector<uint64_t> &sizes,
                                   unsigned threads) {
  std::vector<unsigned> result(sizes.size(), 1);
  uint64_t total = 0;

  for (uint64_t size : sizes)
    total += size;

  if (sizes.empty() || threads <= sizes.size())
    return result;

  const uint64_t extra = threads - sizes.size();
  unsigned given = 0;
  std::vector<uint64_t> remainders(sizes.size(), 0);

  // Each tarball gets the whole number of its share of the extra threads;
  // the threads that are left go to the largest remainders. Without data
  // they are shared equally.
  for (size_t i = 0; i < sizes.size(); i++) {
    uint64_t share = total != 0 ? extra * sizes[i] : extra;
    uint64_t divisor = total != 0 ? total : sizes.size();
    result[i] += static_cast<unsigned>(share / divisor);
    given += static_cast<unsigned>(share / divisor);
    remainders[i] = share % divisor;
  }

  while (given < extra) {
    size_t best = 0;

    for (size_t i = 1; i < sizes.size(); i++) {
      if (remainders[i] > remainders[best])
        best = i;
    }

    result[best]++;
    remainders[best] = 0;
    given++;
  }

  return result;
}

namespace {

// One pass over the chunks for some of the tarballs. 'decoders' threads
// decode, and 'budget' threads are shared by the encoders of the tarballs.
bool extractBatch(const archive::Source &content, const Index &index,
                  const Plan &plan,
                  const std::vector<const OutputPlan *> &outputs,
                  const ExtractOptions &options, unsigned decoders,
                  unsigned budget, ChunkStats &stats,
                  std::vector<std::string> &created, std::string &error) {
  std::vector<std::unique_ptr<Target> > targets;
  std::vector<sdk::ToolchainEntry> toolchain;

  for (const ToolchainItem &item : index.toolchain) {
    if (item.app == plan.app)
      toolchain.push_back(item.entry);
  }

  uint64_t wanted = 0;
  std::vector<uint64_t> sizes;

  for (const OutputPlan *output : outputs) {
    sizes.push_back(output->bytes);
    wanted |= 1ull << output->directory;
  }

  const std::vector<unsigned> threadCounts = splitThreads(sizes, budget);

  for (const OutputPlan *outputPointer : outputs) {
    const OutputPlan &output = *outputPointer;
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

  Router router(targets, index, plan.app, options);

  for (size_t i = 0; i < targets.size(); i++) {
    Target &target = *targets[i];
    const unsigned threads = threadCounts[i];

    target.file.reset(new OutputFile);
    const std::string path =
        util::joinPath(options.outputDir, target.plan->fileName);

    if (!target.file->open(path, options.level, threads,
                           options.reproducible ? ReproducibleBlockSize : 0,
                           error))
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

  ExtractConsumer consumer(index, router, runs, options.fullScan);

  if (!decodeChunks(content, index.chunks, runs, decoders, consumer, stats,
                    error))
    return false;

  for (size_t i = 0; i < targets.size(); i++) {
    if (!router.finishTarget(*targets[i])) {
      error = router.message();
      return false;
    }
  }

  for (size_t i = 0; i < targets.size(); i++) {
    if (!targets[i]->file->finish(error))
      return false;
  }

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

  // -j is the number of threads that decode or encode together (the
  // encoders of liblzma and the decoders). A quarter of them decode, the rest
  // encode, at least one each. Each tarball needs an encoder thread, and an
  // encoder holds about 100 MB, so only as many tarballs are written at
  // a time as there are encoder threads; the others follow in more passes
  // over the chunks (the largest tarballs first).
  const unsigned hashThreads = options.hashing && options.jobs > 1 ? 1 : 0;
  const unsigned jobs = std::max(1u, options.jobs - hashThreads);
  const unsigned decoders = std::max(1u, jobs / 4);
  const unsigned budget = std::max(1u, jobs - decoders);
  std::vector<const OutputPlan *> order;

  for (const OutputPlan &output : plan.outputs)
    order.push_back(&output);

  std::stable_sort(order.begin(), order.end(),
                   [](const OutputPlan *a, const OutputPlan *b) {
                     return a->bytes > b->bytes;
                   });

  // A batch has about half as many tarballs as there are encoder threads,
  // so that the threads that are left over go to the larger ones: one thread
  // for each tarball would hold the largest one back.
  const size_t batchSize = std::max<size_t>(1, (budget + 1) / 2);

  for (size_t start = 0; start < order.size(); start += batchSize) {
    std::vector<const OutputPlan *> batch(
        order.begin() + static_cast<long>(start),
        order.begin() + static_cast<long>(std::min<size_t>(
                            start + batchSize, order.size())));

    if (!extractBatch(content, index, plan, batch, options, decoders, budget,
                      stats, created, error))
      return false;
  }

  return true;
}

} // namespace extract
