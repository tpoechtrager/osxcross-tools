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

#include "extract/dmg.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstring>
#include <map>
#include <memory>
#include <set>

#include "common/base/platform/platform.h"
#include "common/base/udif/trailer.h"
#include "common/base/util/file.h"
#include "common/base/util/format.h"
#include "common/base/util/ordered-pool.h"
#include "common/base/util/text.h"
#include "common/base/util/thread-budget.h"
#include "common/base/util/worker-pool.h"
#include "common/formats/image/hfs-disk.h"
#include "common/formats/image/hfsplus.h"
#include "common/formats/image/udif.h"
#include "extract/index.h"
#include "extract/lion.h"
#include "extract/pax-packages.h"
#include "extract/plan-run.h"
#include "extract/tarballs.h"
#include "sdk/path.h"

namespace extract {

namespace {

// A file that is at most this large is read by the thread that runs the job;
// a larger one is read when its turn comes.
const uint64_t PrefetchLimit = 4u << 20;
// The bytes that the jobs of the files hold at most.
const size_t JobsPerSlot = 4;

// The disk image and the volume in it.
struct DiskImage {
  explicit DiskImage(uint64_t cacheBytes) : udif(cacheBytes) {}

  bool open(const archive::Source &file, std::string &error) {
    if (!udif.open(file, error))
      return false;

    switch (hfs.open(udif, error)) {
    case image::HfsDisk::OPENED:
      return true;
    case image::HfsDisk::NO_VOLUME:
      error = "no HFS+ volume in the disk image (" + error + ")";
      return false;
    default:
      return false;
    }
  }

  image::UdifImage udif;
  image::HfsDisk hfs;
};

// The first walk: the application, the SDK directories and their aliases,
// the files of the toolchain that go into the SDKs, and the installer
// packages.
class Indexer : public image::HfsVisitor {
public:
  Indexer(const image::HfsVolume &volume, Index &index,
          std::vector<image::HfsEntry> &packages)
      : failed(false), entries(0), volume(volume), index(index),
        packages(packages) {}

  Action entry(const image::HfsEntry &e) override;

  bool failed;
  std::string error;
  uint64_t entries;
  // The files "*.pkg" in the root of the volume (the installer of Xcode 4
  // for Lion is one).
  std::vector<image::HfsEntry> installers;
  // The SDK packages that are bundles (Xcode 1 and 2).
  std::vector<PaxPackage> bundles;

private:
  Action stop(const std::string &text) {
    failed = true;
    error = text;
    return STOP;
  }

  const image::HfsVolume &volume;
  Index &index;
  std::vector<image::HfsEntry> &packages;
  std::map<std::string, size_t> directoryIndex;
};

std::string directoryKey(const sdk::Location &location) {
  return location.app + '\0' + location.platform + '\0' + location.sdk;
}

image::HfsVisitor::Action Indexer::entry(const image::HfsEntry &e) {
  entries++;
  const std::string &path = e.path;

  if (e.type == image::HfsEntry::DIRECTORY) {
    if (!sdk::mayContainSdk(path))
      return SKIP;

    if (path.find('/') == std::string::npos && sdk::isAppName(path))
      index.apps.push_back(path);

    const sdk::Location location = sdk::classify(path);

    if (location.kind == sdk::Location::SDK_ENTRY && location.rest.empty() &&
        !location.sdk.empty()) {
      if (index.directories.size() >= MaxSdkDirectories)
        return stop("more SDK directories than this tool handles");

      SdkDirectory directory;
      directory.app = location.app;
      directory.platform = location.platform;
      directory.name = location.sdk;
      directoryIndex[directoryKey(location)] = index.directories.size();
      index.directories.push_back(directory);
    } else if (location.kind == sdk::Location::TOOLCHAIN &&
               !location.rest.empty() &&
               keptToolchainPath(location.rest, true)) {
      ToolchainItem item;
      item.app = location.app;
      item.entry.type = sdk::ToolchainEntry::DIRECTORY;
      item.entry.path = location.rest;
      item.entry.mode = e.mode & 07777;
      item.entry.uid = e.uid;
      item.entry.gid = e.gid;
      item.entry.mtime = e.mtime;
      index.toolchain.push_back(item);
    }

    return CONTINUE;
  }

  if (e.type != image::HfsEntry::FILE && e.type != image::HfsEntry::SYMLINK)
    return CONTINUE;

  if (e.type == image::HfsEntry::FILE &&
      path.find('/') == std::string::npos && util::endsWith(path, ".pkg"))
    installers.push_back(e);

  // The SDK packages of Xcode 1 and 2 are bundles with an archive in them.
  std::string bundleName;

  if (e.type == image::HfsEntry::FILE &&
      sdk::isSdkPackageArchive(path, bundleName)) {
    PaxPackage bundle;
    bundle.name = bundleName;
    bundle.archive = e;
    bundles.push_back(bundle);
    return CONTINUE;
  }

  // The installer packages of an old image: Packages/MacOSX10.6.pkg.
  if (util::startsWith(path, "Packages/") &&
      path.find('/', 9) == std::string::npos) {
    if (e.type == image::HfsEntry::FILE &&
        sdk::isSdkPackageName(path.substr(9))) {
      PackageFile package;
      package.name = path.substr(9);
      package.size = e.size;
      index.packages.push_back(package);
      packages.push_back(e);
    }

    return CONTINUE;
  }

  const sdk::Location location = sdk::classify(path);
  std::string error;

  if (location.kind == sdk::Location::SDK_ENTRY) {
    if (location.rest.empty()) {
      // A symbolic link in the SDKs directory is an alias of an SDK.
      if (e.type == image::HfsEntry::SYMLINK) {
        SdkLink link;
        link.app = location.app;
        link.platform = location.platform;
        link.name = location.sdk;

        if (!volume.readLink(e, link.target, error))
          return stop(path + ": " + error);

        index.links.push_back(link);
      }

      return CONTINUE;
    }

    std::map<std::string, size_t>::const_iterator it =
        directoryIndex.find(directoryKey(location));

    if (it == directoryIndex.end())
      return CONTINUE;

    SdkDirectory &directory = index.directories[it->second];

    if (e.type == image::HfsEntry::FILE) {
      directory.bytes += e.size;

      if (location.rest == "usr/include/c++/v1/version")
        directory.hasLibcxxVersion = true;
    }

    return CONTINUE;
  }

  if (location.kind == sdk::Location::TOOLCHAIN &&
      keptToolchainPath(location.rest, false)) {
    if (index.toolchainBytes + e.size > MaxToolchainBytes)
      return stop("the toolchain files for the SDKs are larger than "
                  "expected");

    index.toolchainBytes += e.size;
    ToolchainItem item;
    item.app = location.app;
    sdk::ToolchainEntry &t = item.entry;
    t.type = e.type == image::HfsEntry::SYMLINK
                 ? sdk::ToolchainEntry::SYMLINK
                 : sdk::ToolchainEntry::FILE;
    t.path = location.rest;
    t.mode = e.mode & 07777;
    t.uid = e.uid;
    t.gid = e.gid;
    t.mtime = e.mtime;

    if (e.type == image::HfsEntry::SYMLINK) {
      if (!volume.readLink(e, t.link, error))
        return stop(path + ": " + error);
    } else {
      t.data.resize(static_cast<size_t>(e.size));

      if (e.size != 0 &&
          !volume.readFile(e, 0, t.data.data(), t.data.size(), error))
        return stop(path + ": " + error);
    }

    index.toolchain.push_back(item);
  }

  return CONTINUE;
}

// One entry of an SDK, with its content if that is small. Run by the threads
// of a pool; the entries are taken in the order of the walk.
class EntryJob : public util::OrderedJob {
public:
  EntryJob(const image::HfsVolume &volume, util::ThreadBudget &budget,
           const image::HfsEntry &entry, uint64_t id)
      : entry(entry), id(id), volume(volume), budget(budget), loaded(false),
        ok(true) {}

  void run() override {
    const bool symlink = entry.type == image::HfsEntry::SYMLINK;

    if (!symlink && (entry.type != image::HfsEntry::FILE || entry.size == 0 ||
                     entry.size > PrefetchLimit))
      return;

    util::BudgetSlot slot(&budget);

    if (symlink) {
      std::string target;
      ok = volume.readLink(entry, target, error);
      data.assign(target.begin(), target.end());
    } else {
      data.resize(static_cast<size_t>(entry.size));
      ok = volume.readFile(entry, 0, data.data(), data.size(), error);
    }

    loaded = ok;
  }

  image::HfsEntry entry;
  uint64_t id;
  std::vector<uint8_t> data;

private:
  const image::HfsVolume &volume;
  util::ThreadBudget &budget;

public:
  bool loaded;
  bool ok;
  std::string error;
};

// The second walk: gives the entries of the SDKs that are written to the
// pool, in the order of the catalog.
class Feeder : public image::HfsVisitor {
public:
  Feeder(const image::HfsVolume &volume, util::ThreadBudget &budget,
         util::OrderedPool &pool, const Index &index, const Plan &plan)
      : next(0), volume(volume), budget(budget), pool(pool), app(plan.app) {
    for (const OutputPlan &output : plan.outputs) {
      if (!output.package)
        routes.insert(output.platform + '\0' +
                      index.directories[output.directory].name);
    }
  }

  Action entry(const image::HfsEntry &e) override {
    const std::string &path = e.path;

    if (e.type == image::HfsEntry::DIRECTORY && !sdk::mayContainSdk(path))
      return SKIP;

    const sdk::Location location = sdk::classify(path);

    if (location.kind != sdk::Location::SDK_ENTRY)
      return CONTINUE;

    // The SDKs that are not written are not entered.
    const bool wanted =
        location.app == app &&
        routes.count(location.platform + '\0' + location.sdk) != 0;

    if (!wanted)
      return e.type == image::HfsEntry::DIRECTORY && !location.sdk.empty()
                 ? SKIP
                 : CONTINUE;

    std::unique_ptr<util::OrderedJob> job(
        new EntryJob(volume, budget, e, next++));

    // The pool refuses jobs after an error of the consumer.
    return pool.submit(std::move(job)) ? CONTINUE : STOP;
  }

  uint64_t next;

private:
  const image::HfsVolume &volume;
  util::ThreadBudget &budget;
  util::OrderedPool &pool;
  std::string app;
  std::set<std::string> routes;
};

// Writes the SDKs of a disk image: the tarballs, and the installer packages
// as they are.
class DiskWriter : public SdkWriter {
public:
  DiskWriter(DiskImage &image, const Index &index,
             const std::vector<image::HfsEntry> &packages,
             const std::vector<PaxPackage> &bundles,
             const std::vector<size_t> &bundleOf)
      : image(image), index(index), packages(packages), bundles(bundles),
        bundleOf(bundleOf), files(0), bytes(0) {}

  bool write(const Plan &plan, const ExtractOptions &options,
             std::vector<std::string> &created, std::string &error) override;

  void report(Reporter &reporter) override {
    reporter.line(VERBOSE,
                  "  Disk image: " + util::plural(files, "file", "files") +
                      ", " + util::formatBytes(bytes) + " of content, " +
                      util::formatSeconds(secondsSince(began)));
  }

private:
  bool writeTarballs(const Plan &plan, const ExtractOptions &options,
                     std::vector<std::string> &created, std::string &error);
  bool copyPackages(const Plan &plan, const ExtractOptions &options,
                    std::vector<std::string> &created, std::string &error);

  DiskImage &image;
  const Index &index;
  const std::vector<image::HfsEntry> &packages;
  // The SDKs of Xcode 1 and 2, which are in archives of their packages
  // instead of in the catalog: the packages, and the package of each SDK
  // directory of the index.
  const std::vector<PaxPackage> &bundles;
  const std::vector<size_t> &bundleOf;
  uint64_t files;
  uint64_t bytes;
  std::chrono::steady_clock::time_point began;
};

bool DiskWriter::copyPackages(const Plan &plan, const ExtractOptions &options,
                              std::vector<std::string> &created,
                              std::string &error) {
  for (const OutputPlan &output : plan.outputs) {
    if (!output.package)
      continue;

    const image::HfsEntry *entry = nullptr;

    for (const image::HfsEntry &candidate : packages) {
      if (candidate.path == "Packages/" + output.fileName)
        entry = &candidate;
    }

    if (entry == nullptr) {
      error = "the package " + output.fileName + " is gone";
      return false;
    }

    const std::string path =
        util::joinPath(options.outputDir, output.fileName);
    platform::FileWriter writer;

    if (!writer.open(path)) {
      error = "cannot create " + path;
      return false;
    }

    created.push_back(path);
    std::vector<uint8_t> buffer(1u << 20);

    for (uint64_t pos = 0; pos < entry->size;) {
      const size_t part = static_cast<size_t>(
          std::min<uint64_t>(buffer.size(), entry->size - pos));

      if (!image.hfs.volume().readFile(*entry, pos, buffer.data(), part,
                                       error) ||
          !writer.write(buffer.data(), part)) {
        if (error.empty())
          error = "cannot write " + path;

        return false;
      }

      pos += part;
    }

    if (!writer.close()) {
      error = "cannot write " + path;
      return false;
    }

    bytes += entry->size;
    files++;

    if (options.reporter != nullptr)
      options.reporter->line(NORMAL, "Wrote " + path + " (" +
                                         util::formatBytes(entry->size) +
                                         ", copied as it is)");
  }

  return true;
}

bool DiskWriter::writeTarballs(const Plan &plan, const ExtractOptions &options,
                               std::vector<std::string> &created,
                               std::string &error) {
  bool any = false;

  for (const OutputPlan &output : plan.outputs)
    any = any || !output.package;

  if (!any)
    return true;

  // -j is the number of threads that read files, decode or compress.
  const unsigned slots = std::max(1u, options.jobs);
  util::ThreadBudget budget(slots);
  util::WorkerPool blocks(budget, slots, slots + 2);

  if (blocks.getThreadCount() == 0) {
    error = "cannot start threads";
    return false;
  }

  TarballSet tarballs(index, plan, options, blocks);
  const size_t first = created.size();

  struct AbortOnFailure {
    explicit AbortOnFailure(util::WorkerPool &pool) : pool(pool), ok(false) {}
    ~AbortOnFailure() {
      if (!ok)
        pool.abort();
    }

    util::WorkerPool &pool;
    bool ok;
  } guard(blocks);

  if (!tarballs.open(created, error))
    return false;

  tarballs.describe(budget);
  uint64_t totalBytes = 0;

  for (const OutputPlan &output : plan.outputs)
    totalBytes += output.package ? 0 : output.bytes;

  util::OrderedPool pool(slots, slots * JobsPerSlot + 2);

  if (pool.getThreadCount() == 0) {
    error = "cannot start threads";
    return false;
  }

  Feeder feeder(image.hfs.volume(), budget, pool, index, plan);
  bool walked = true;
  std::string walkError;
  platform::Thread producer;

  if (!producer.start([&]() {
        walked = image.hfs.volume().walk(feeder, walkError);
        pool.close();
      })) {
    error = "cannot start a thread";
    return false;
  }

  Router &router = tarballs.router();
  const std::chrono::steady_clock::time_point started =
      std::chrono::steady_clock::now();
  bool ok = true;

  for (;;) {
    std::unique_ptr<util::OrderedJob> base = pool.take();

    if (!base)
      break;

    EntryJob &job = static_cast<EntryJob &>(*base);
    const image::HfsEntry &e = job.entry;

    if (!job.ok) {
      error = e.path + ": " + job.error;
      ok = false;
      break;
    }

    archive::CpioEntry entry;
    entry.name = e.path;
    entry.mode = e.mode;
    entry.uid = e.uid;
    entry.gid = e.gid;
    entry.nlink = 1;
    entry.mtime = e.mtime < 0 ? 0 : static_cast<uint64_t>(e.mtime);
    entry.size = e.type == image::HfsEntry::SYMLINK ? job.data.size() : e.size;
    entry.headerOffset = job.id;
    files++;
    bytes += e.type == image::HfsEntry::FILE ? e.size : 0;
    const archive::CpioHandler::Action action = router.entry(entry);

    if (router.hasFailed()) {
      error = router.message();
      ok = false;
      break;
    }

    if (action == archive::CpioHandler::READ_DATA) {
      bool good = true;

      if (job.loaded) {
        good = router.data(entry, job.data.data(), job.data.size());
      } else {
        // A file that is too large for the job: read here, in pieces.
        std::vector<uint8_t> piece(1u << 20);

        for (uint64_t pos = 0; good && pos < e.size;) {
          const size_t part = static_cast<size_t>(
              std::min<uint64_t>(piece.size(), e.size - pos));

          // The slot is not held across router.data(): that call can block in
          // WorkerPool::submit(), and a pool worker needs a slot to take the
          // job that would unblock it.
          {
            util::BudgetSlot slot(&budget);
            good = image.hfs.volume().readFile(e, pos, piece.data(), part,
                                               error);
          }

          good = good && router.data(entry, piece.data(), part);
          pos += part;
        }
      }

      if (!good) {
        if (router.hasFailed())
          error = router.message();
        else if (error.empty())
          error = e.path + ": cannot read the file";

        ok = false;
        break;
      }
    }

    if (!router.entryEnd(entry)) {
      error = router.message();
      ok = false;
      break;
    }

    if (tarballs.due()) {
      const double elapsed = std::chrono::duration<double>(
          std::chrono::steady_clock::now() - started).count();
      char text[128];
      snprintf(text, sizeof(text), "  Extracting: %u%% (%s of %s), %s/s",
               static_cast<unsigned>(
                   totalBytes == 0
                       ? 100
                       : std::min<uint64_t>(100, bytes * 100 / totalBytes)),
               util::formatBytes(bytes).c_str(),
               util::formatBytes(totalBytes).c_str(),
               util::formatBytes(
                   elapsed > 0 ? static_cast<uint64_t>(bytes / elapsed) : 0)
                   .c_str());
      tarballs.show(text);
    }
  }

  if (!ok)
    pool.abort();

  producer.join();

  if (!ok)
    return false;

  if (!walked) {
    error = walkError;
    return false;
  }

  if (!tarballs.finish(created, first, error))
    return false;

  guard.ok = true;
  return true;
}

bool DiskWriter::write(const Plan &plan, const ExtractOptions &options,
                       std::vector<std::string> &created, std::string &error) {
  if (!util::makeDirectories(options.outputDir)) {
    error = "cannot make the directory " + options.outputDir;
    return false;
  }

  began = std::chrono::steady_clock::now();

  if (!copyPackages(plan, options, created, error))
    return false;

  if (bundles.empty())
    return writeTarballs(plan, options, created, error);

  bool any = false;

  for (const OutputPlan &output : plan.outputs)
    any = any || !output.package;

  return !any || writePaxTarballs(image.hfs.volume(), bundles, bundleOf, index,
                                  plan, options, created, error);
}

} // unnamed namespace

bool isDiskImage(const archive::Source &file) {
  if (file.size() < udif::TrailerSize)
    return false;

  // The magic is in the first four bytes of the trailer.
  uint8_t trailer[4];
  std::string ignored;
  return file.read(file.size() - udif::TrailerSize, trailer, sizeof(trailer),
                   ignored) &&
         udif::hasMagic(trailer);
}

bool processDiskImage(const archive::FileSource &file, const std::string &path,
                      const std::string &fileName, const RunOptions &options,
                      std::ostream &out, Reporter &report,
                      std::chrono::steady_clock::time_point started,
                      std::string &error) {
  report.line(NORMAL, "Reading " + fileName + " (" +
                          util::formatBytes(file.size()) + ")");
  // The blocks that are cached: a few more than the threads need.
  DiskImage image(static_cast<uint64_t>(std::max(1u, options.extract.jobs) +
                                        4) * (4u << 20));
  std::unique_ptr<PhaseNotice> notice(
      new PhaseNotice(report, "Reading the disk image",
                      archive::bytesReadFromNow(file), file.size()));

  if (!image.open(file, error)) {
    error = path + ": " + error;
    return false;
  }

  notice->end();

  report.line(VERBOSE,
              "  UDIF disk image of " + util::formatBytes(image.udif.size()) +
                  " in " +
                  util::plural(image.udif.blocks().size(), "block", "blocks") +
                  ", partitions: " + image.hfs.partition().scheme +
                  ", HFS+ volume '" + image.hfs.volume().volumeName() + "'");

  Index index;
  std::vector<image::HfsEntry> packages;
  Indexer indexer(image.hfs.volume(), index, packages);
  const std::chrono::steady_clock::time_point begin =
      std::chrono::steady_clock::now();
  std::string walkError;
  notice.reset(new PhaseNotice(report, "Reading the index",
                               archive::bytesReadFromNow(file), file.size()));
  const bool walked = image.hfs.volume().walk(indexer, walkError);
  notice->end();

  if (!walked || indexer.failed) {
    error = path + ": " + (indexer.failed ? indexer.error : walkError);
    return false;
  }

  report.line(
      VERBOSE,
      "  Catalog walk: " + util::plural(indexer.entries, "entry", "entries") +
          " seen, " + util::formatSeconds(secondsSince(begin)));
  // An image without Xcode and SDK packages may be the installer for Lion.
  if (index.apps.empty() && index.packages.empty() &&
      !indexer.installers.empty()) {
    bool recognized = false;
    const bool done = processLionInstaller(
        image.hfs.volume(), indexer.installers, file, path, options, out,
        report, started, recognized, error);

    if (recognized)
      return done;
  }

  // Xcode 1 and 2 have their SDKs in archives of bundle packages. A disk image
  // with an application or with the single package files is read as before.
  std::vector<PaxPackage> bundles;
  std::vector<size_t> bundleOf;

  if (index.apps.empty() && index.packages.empty() &&
      !indexer.bundles.empty()) {
    bundles = indexer.bundles;
    notice.reset(new PhaseNotice(report, "Reading the SDK packages",
                                 archive::bytesReadFromNow(file),
                                 file.size()));

    if (!indexPaxPackages(image.hfs.volume(), bundles, index, bundleOf,
                          error)) {
      error = path + ": " + error;
      return false;
    }

    notice->end();
    report.line(VERBOSE, "  " + util::plural(bundles.size(), "SDK package",
                                             "SDK packages") +
                             " with an archive (Xcode 1 and 2)");
  }

  DiskWriter writer(image, index, packages, bundles, bundleOf);
  return runPlan(path, index, options, out, report, started, writer, error);
}

} // namespace extract
