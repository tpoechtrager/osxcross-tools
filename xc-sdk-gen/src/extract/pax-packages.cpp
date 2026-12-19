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

#include "extract/pax-packages.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <map>
#include <memory>
#include <set>

#include "common/base/util/file.h"
#include "common/base/util/format.h"
#include "common/base/util/text.h"
#include "common/base/util/thread-budget.h"
#include "common/base/util/worker-pool.h"
#include "common/formats/archive/gzip-cpio.h"
#include "extract/tarballs.h"
#include "sdk/path.h"

namespace extract {

namespace {

const char *const AppName = "Xcode.app";
const char *const MacSdks =
    "Xcode.app/Contents/Developer/Platforms/MacOSX.platform/Developer/SDKs/";

// The path below the SDKs directory ("MacOSX10.4u.sdk/usr/include"), or false
// for an entry that is not in it.
bool sdkPath(const std::string &name, std::string &rest) {
  const std::string path = sdk::stripDotSlash(name);

  for (const char *prefix : {"Developer/SDKs/", "SDKs/"}) {
    if (util::startsWith(path, prefix)) {
      rest = path.substr(strlen(prefix));
      return !rest.empty();
    }
  }

  return false;
}

std::string firstPart(const std::string &rest) {
  return rest.substr(0, rest.find('/'));
}

// The first pass: the SDK directories, their sizes and the links.
class PaxIndexer : public archive::CpioHandler {
public:
  PaxIndexer(Index &index, size_t package, std::vector<size_t> &packageOf)
      : index(index), package(package), packageOf(packageOf),
        isLink(false) {}

  Action entry(const archive::CpioEntry &e) override {
    isLink = false;
    std::string rest;

    if (!sdkPath(e.name, rest))
      return SKIP_DATA;

    const std::string name = firstPart(rest);

    if (rest == name) {
      // The SDK directory itself, or an alias of one.
      if (e.isDirectory() && util::endsWith(name, ".sdk")) {
        if (directories.count(name)) {
          error = "the SDK directory " + name + " is in the archive twice";
          return STOP;
        }

        if (index.directories.size() >= MaxSdkDirectories) {
          error = "more SDK directories than this tool handles";
          return STOP;
        }

        SdkDirectory directory;
        directory.app = AppName;
        directory.platform = "MacOSX";
        directory.name = name;
        directories[name] = index.directories.size();
        index.directories.push_back(directory);
        packageOf.push_back(package);
        return SKIP_DATA;
      }

      if (e.isSymlink()) {
        if (index.links.size() >= MaxSdkLinks) {
          error = "more SDK aliases than this tool handles";
          return STOP;
        }

        if (e.size > MaxLinkTargetSize) {
          error = "the target of the symbolic link " + e.name + " has " +
                  std::to_string(e.size) + " bytes, which is too long";
          return STOP;
        }

        isLink = true;
        link = SdkLink();
        link.app = AppName;
        link.platform = "MacOSX";
        link.name = name;
        return READ_DATA;
      }

      return SKIP_DATA;
    }

    const auto it = directories.find(name);

    if (it != directories.end() && e.isRegular()) {
      index.directories[it->second].bytes += e.size;

      if (rest.compare(name.size(), std::string::npos,
                       "/usr/include/c++/v1/version") == 0)
        index.directories[it->second].hasLibcxxVersion = true;

      // An odc archive has the data with every link of a file. Links
      // without data would be empty files in the tarball.
      if (e.nlink > 1)
        noteLink(e);
    }

    return SKIP_DATA;
  }

  bool data(const archive::CpioEntry &, const uint8_t *bytes,
            size_t size) override {
    link.target.append(bytes, bytes + size);
    return true;
  }

  bool entryEnd(const archive::CpioEntry &) override {
    if (isLink)
      index.links.push_back(link);

    return true;
  }

  // Why the pass was stopped, or empty.
  const std::string &failure() const { return error; }

  // The name of a hard link that has no data while another link of the file
  // has, or empty.
  const std::string &emptyLinkName() const { return emptyLink; }

private:
  void noteLink(const archive::CpioEntry &e) {
    const std::pair<uint64_t, uint64_t> key(e.dev, e.ino);
    auto it = seen.find(key);

    if (it == seen.end())
      seen[key] = e.size != 0;
    else if (it->second != (e.size != 0) && emptyLink.empty())
      emptyLink = e.name;
  }

  Index &index;
  size_t package;
  std::vector<size_t> &packageOf;
  std::map<std::string, size_t> directories;
  std::map<std::pair<uint64_t, uint64_t>, bool> seen;
  std::string emptyLink;
  std::string error;
  bool isLink;
  SdkLink link;
};

// The second pass: the entries of the wanted SDKs go to the router, with the
// names of an Xcode.
class PaxFeeder : public archive::CpioHandler {
public:
  PaxFeeder(Router &router, const std::set<std::string> &wanted,
            TarballSet &tarballs, uint64_t total, uint64_t &done)
      : router(router), wanted(wanted), tarballs(tarballs), total(total),
        done(done), started(std::chrono::steady_clock::now()) {}

  Action entry(const archive::CpioEntry &e) override {
    std::string rest;

    if (!sdkPath(e.name, rest) || !wanted.count(firstPart(rest)))
      return SKIP_DATA;

    current = e;
    current.name = MacSdks + rest;
    current.nlink = 1;
    return router.entry(current);
  }

  bool data(const archive::CpioEntry &, const uint8_t *bytes,
            size_t size) override {
    done += size;
    return router.data(current, bytes, size);
  }

  bool entryEnd(const archive::CpioEntry &) override {
    if (!router.entryEnd(current))
      return false;

    if (tarballs.due()) {
      const double elapsed = std::chrono::duration<double>(
          std::chrono::steady_clock::now() - started).count();
      char text[128];
      snprintf(text, sizeof(text), "  Extracting: %u%% (%s of %s), %s/s",
               static_cast<unsigned>(
                   total == 0 ? 100 : std::min<uint64_t>(100, done * 100 /
                                                                  total)),
               util::formatBytes(done).c_str(),
               util::formatBytes(total).c_str(),
               util::formatBytes(elapsed > 0
                                     ? static_cast<uint64_t>(done / elapsed)
                                     : 0)
                   .c_str());
      tarballs.show(text);
    }

    return true;
  }

private:
  Router &router;
  const std::set<std::string> &wanted;
  TarballSet &tarballs;
  uint64_t total;
  uint64_t &done;
  std::chrono::steady_clock::time_point started;
  archive::CpioEntry current;
};

} // unnamed namespace

bool indexPaxPackages(const image::HfsVolume &volume,
                      const std::vector<PaxPackage> &packages, Index &index,
                      std::vector<size_t> &packageOf, std::string &error) {
  for (size_t i = 0; i < packages.size(); i++) {
    image::HfsFileSource source(volume, packages[i].archive);
    PaxIndexer indexer(index, i, packageOf);

    if (!archive::readGzipCpio(source, indexer, error)) {
      error = packages[i].archive.path + ": " + error;
      return false;
    }

    if (!indexer.failure().empty()) {
      error = packages[i].archive.path + ": " + indexer.failure();
      return false;
    }

    if (!indexer.emptyLinkName().empty()) {
      error = packages[i].archive.path + ": " + indexer.emptyLinkName() +
              " is a hard link without data, which is not supported";
      return false;
    }

    if (index.directories.size() > MaxSdkDirectories) {
      error = "more SDK directories than this tool handles";
      return false;
    }
  }

  index.apps.push_back(AppName);
  index.label = "the disk image";
  return true;
}

bool writePaxTarballs(const image::HfsVolume &volume,
                      const std::vector<PaxPackage> &packages,
                      const std::vector<size_t> &packageOf, const Index &index,
                      const Plan &plan, const ExtractOptions &options,
                      std::vector<std::string> &created, std::string &error) {
  // -j is the number of threads that compress.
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
  uint64_t total = 0;

  for (const OutputPlan &output : plan.outputs)
    total += output.bytes;

  uint64_t done = 0;

  for (size_t i = 0; i < packages.size(); i++) {
    std::set<std::string> wanted;

    for (const OutputPlan &output : plan.outputs) {
      if (!output.package && packageOf[output.directory] == i)
        wanted.insert(index.directories[output.directory].name);
    }

    if (wanted.empty())
      continue;

    image::HfsFileSource source(volume, packages[i].archive);
    PaxFeeder feeder(tarballs.router(), wanted, tarballs, total, done);

    if (!archive::readGzipCpio(source, feeder, error)) {
      if (tarballs.router().hasFailed())
        error = tarballs.router().message();

      error = packages[i].archive.path + ": " + error;
      return false;
    }

    if (tarballs.router().hasFailed()) {
      error = tarballs.router().message();
      return false;
    }
  }

  if (!tarballs.finish(created, first, error))
    return false;

  guard.ok = true;
  return true;
}

} // namespace extract
