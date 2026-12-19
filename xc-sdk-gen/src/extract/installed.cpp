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

#include "extract/installed.h"

#include <set>

#include "common/base/platform/platform.h"
#include "common/base/platform/tree.h"
#include "common/base/util/file.h"
#include "common/base/util/format.h"
#include "common/formats/archive/cpio.h"
#include "extract/clt.h"
#include "extract/index.h"
#include "extract/plan-run.h"
#include "extract/pump.h"
#include "sdk/path.h"

namespace extract {

namespace {

// The types in the mode of a cpio entry.
const uint32_t TypeRegular = 0100000;
const uint32_t TypeDirectory = 0040000;
const uint32_t TypeSymlink = 0120000;

// Where the SDKs are in the directory.
struct Layout {
  Layout() : tools(false) {}

  bool tools;
  // The directory that is walked: Contents/Developer of an Xcode, or the
  // directory of the Command Line Tools.
  std::string root;
  // The name of the application in the paths of an .xip, which the rest of the
  // tool knows: the name of the directory of an Xcode, else "Xcode.app".
  std::string app;
};

// Looks at the first levels of the directory to tell what it is.
class Probe : public platform::TreeVisitor {
public:
  Probe()
      : contentsDeveloper(false), developer(false), sdks(false),
        toolsDirectory(false) {}

  Action entry(const platform::TreeEntry &e) override {
    if (e.type != platform::FILE_DIRECTORY)
      return CONTINUE;

    const std::string &path = e.path;

    if (path == "Contents" || path == "Library" || path == "Library/Developer")
      return CONTINUE;

    if (path == "Contents/Developer")
      contentsDeveloper = true;
    else if (path == "Platforms" || path == "Toolchains")
      developer = true;
    else if (path == "SDKs")
      sdks = true;
    else if (path == "Library/Developer/CommandLineTools")
      toolsDirectory = true;

    return SKIP;
  }

  bool contentsDeveloper;
  bool developer;
  bool sdks;
  bool toolsDirectory;
};

// The name of the application for the paths: 'path' is the application, or its
// Contents/Developer directory.
std::string applicationName(const std::string &path, bool isDeveloper) {
  std::string directory = platform::getAbsolutePath(path);

  if (isDeveloper) {
    const std::string parent = util::getDirName(directory);

    if (util::getBaseName(directory) != "Developer" ||
        util::getBaseName(parent) != "Contents")
      return "Xcode.app";

    directory = util::getDirName(parent);
  }

  const std::string name = util::getBaseName(directory);
  return sdk::isAppName(name) ? name : "Xcode.app";
}

bool findLayout(const std::string &path, Layout &layout, std::string &error) {
  Probe probe;

  if (!platform::walkTree(path, probe, error))
    return false;

  if (probe.contentsDeveloper) {
    layout.root = path + "/Contents/Developer";
    layout.app = applicationName(path, false);
  } else if (probe.developer) {
    layout.root = path;
    layout.app = applicationName(path, true);
  } else if (probe.sdks) {
    layout.tools = true;
    layout.root = path;
    layout.app = "Xcode.app";
  } else if (probe.toolsDirectory) {
    layout.tools = true;
    layout.root = path + "/Library/Developer/CommandLineTools";
    layout.app = "Xcode.app";
  } else {
    error = path +
            ": not an Xcode application (Xcode.app or its Contents/Developer "
            "directory) and not a Command Line Tools directory";
    return false;
  }

  return true;
}

// The path that an entry of the directory has in an .xip: the application
// above the Developer directory of an Xcode; for the Command Line Tools, the
// SDK of macOS in an Xcode, and the libc++ headers in its toolchain, as the
// Command Line Tools .dmg is read (clt.cpp). 'rest' is the path from the
// root. Returns false for an entry that is not read; for a directory,
// 'descend' says whether to look at what is in it.
bool virtualPath(const Layout &layout, const std::string &rest,
                 bool isDirectory, std::string &path, bool &descend) {
  static const std::string Dev = "/Contents/Developer/";
  const std::string toolchain =
      "Toolchains/XcodeDefault.xctoolchain/";
  descend = false;

  if (!layout.tools) {
    path = layout.app + Dev + rest;
    descend = isDirectory && sdk::mayContainSdk(path);
    return true;
  }

  static const std::string Libcxx = "usr/include/c++/v1";

  if (rest == "SDKs" || rest == "usr" || rest == "usr/include" ||
      rest == "usr/include/c++") {
    descend = isDirectory;
    return false;
  }

  if (rest.compare(0, 5, "SDKs/") == 0) {
    path = layout.app + Dev + "Platforms/MacOSX.platform/Developer/" + rest;
  } else if (rest == Libcxx || rest.compare(0, Libcxx.size() + 1,
                                            Libcxx + "/") == 0) {
    path = layout.app + Dev + toolchain + rest;
  } else {
    return false;
  }

  descend = isDirectory;
  return true;
}

archive::CpioEntry makeEntry(const platform::TreeEntry &t,
                             const std::string &path, uint64_t id) {
  archive::CpioEntry entry;
  entry.name = path;
  entry.mode = t.mode;
  entry.uid = t.uid;
  entry.gid = t.gid;
  entry.nlink = 1;
  entry.mtime = t.modificationTime < 0
                    ? 0
                    : static_cast<uint64_t>(t.modificationTime);
  entry.headerOffset = id;
  entry.dataOffset = id;

  switch (t.type) {
  case platform::FILE_REGULAR:
    entry.mode |= TypeRegular;
    entry.size = t.size;
    break;
  case platform::FILE_DIRECTORY:
    entry.mode |= TypeDirectory;
    break;
  default:
    entry.mode |= TypeSymlink;
    entry.size = t.link.size();
  }

  return entry;
}

bool readWhole(const std::string &path, uint64_t size,
               std::vector<uint8_t> &data, std::string &error) {
  platform::FileReader reader;
  size_t count = 0;
  data.resize(static_cast<size_t>(size));

  if (!reader.open(path) ||
      (size != 0 && !reader.read(0, data.data(), data.size(), count))) {
    error = path + ": " + platform::getErrorMessage(errno);
    return false;
  }

  if (count != data.size()) {
    error = path + ": the file changed while it was read";
    return false;
  }

  return true;
}

// The first walk: the entries that the index needs go to the handler of the
// index, which wants them as the entries of a cpio archive.
class Indexer : public platform::TreeVisitor {
public:
  Indexer(const Layout &layout, archive::CpioHandler &handler,
          const IndexBuilder &builder, std::string &error)
      : failed(false), entries(0), layout(layout), handler(handler),
        builder(builder), error(error), next(0) {}

  Action entry(const platform::TreeEntry &t) override {
    entries++;

    if (t.type != platform::FILE_REGULAR &&
        t.type != platform::FILE_DIRECTORY && t.type != platform::FILE_SYMLINK)
      return CONTINUE;

    std::string path;
    bool descend;
    const bool wanted =
        virtualPath(layout, t.path, t.type == platform::FILE_DIRECTORY, path,
                    descend);
    const Action skip = descend ? CONTINUE : SKIP;

    if (!wanted || sdk::classify(path).kind == sdk::Location::OTHER)
      return t.type == platform::FILE_DIRECTORY ? skip : CONTINUE;

    archive::CpioEntry e = makeEntry(t, path, next++);
    const archive::CpioHandler::Action action = handler.entry(e);

    if (builder.hasFailed())
      return STOP;

    if (action == archive::CpioHandler::READ_DATA) {
      std::vector<uint8_t> data;

      if (t.type == platform::FILE_SYMLINK) {
        data.assign(t.link.begin(), t.link.end());
      } else if (!readWhole(layout.root + "/" + t.path, t.size, data,
                            error)) {
        failed = true;
        return STOP;
      }

      if (!handler.data(e, data.data(), data.size()))
        return STOP;
    }

    if (!handler.entryEnd(e))
      return STOP;

    return t.type == platform::FILE_DIRECTORY ? skip : CONTINUE;
  }

  bool failed;
  uint64_t entries;

private:
  const Layout &layout;
  archive::CpioHandler &handler;
  const IndexBuilder &builder;
  std::string &error;
  uint64_t next;
};

// One entry of an SDK in the directory.
class TreeJob : public PumpJob {
public:
  TreeJob(util::ThreadBudget &budget, uint64_t id,
          const platform::TreeEntry &t, const std::string &name,
          const std::string &fullPath)
      : PumpJob(budget, id), fullPath(fullPath) {
    entry = makeEntry(t, name, id);
  }

  bool readLinkTarget(std::string &target, std::string &message) override {
    if (platform::readLink(fullPath, target))
      return true;

    message = platform::getErrorMessage(errno);
    return false;
  }

  bool readFileAt(uint64_t offset, uint8_t *buffer, size_t size,
                  std::string &message) override {
    platform::FileReader reader;
    size_t count = 0;

    if (!reader.open(fullPath) || !reader.read(offset, buffer, size, count)) {
      message = platform::getErrorMessage(errno);
      return false;
    }

    if (count != size) {
      message = "the file changed while it was read";
      return false;
    }

    return true;
  }

private:
  std::string fullPath;
};

// The second walk: the entries of the SDKs that are written go to the pool, in
// the order of the walk.
class Feeder : public platform::TreeVisitor {
public:
  Feeder(const Layout &layout, util::ThreadBudget &budget,
         util::OrderedPool &pool, const Index &index, const Plan &plan)
      : layout(layout), budget(budget), pool(pool), app(plan.app), next(0) {
    for (const OutputPlan &output : plan.outputs)
      routes.insert(output.platform + '\0' +
                    index.directories[output.directory].name);
  }

  Action entry(const platform::TreeEntry &t) override {
    if (t.type != platform::FILE_REGULAR &&
        t.type != platform::FILE_DIRECTORY && t.type != platform::FILE_SYMLINK)
      return CONTINUE;

    const bool isDirectory = t.type == platform::FILE_DIRECTORY;
    std::string path;
    bool descend;

    if (!virtualPath(layout, t.path, isDirectory, path, descend))
      return descend ? CONTINUE : SKIP;

    const sdk::Location location = sdk::classify(path);

    if (location.kind != sdk::Location::SDK_ENTRY)
      // The toolchain is in the index already.
      return isDirectory && (location.kind == sdk::Location::TOOLCHAIN ||
                             !descend)
                 ? SKIP
                 : CONTINUE;

    // The SDKs that are not written are not entered.
    const bool wanted =
        location.app == app &&
        routes.count(location.platform + '\0' + location.sdk) != 0;

    if (!wanted)
      return isDirectory && !location.sdk.empty() ? SKIP : CONTINUE;

    std::unique_ptr<util::OrderedJob> job(new TreeJob(
        budget, next++, t, path, layout.root + "/" + t.path));

    // The pool refuses jobs after an error of the consumer.
    return pool.submit(std::move(job)) ? CONTINUE : STOP;
  }

private:
  const Layout &layout;
  util::ThreadBudget &budget;
  util::OrderedPool &pool;
  std::string app;
  uint64_t next;
  std::set<std::string> routes;
};

class TreeWriter : public SdkWriter {
public:
  TreeWriter(const Layout &layout, const Index &index)
      : layout(layout), index(index), files(0), bytes(0) {}

  bool write(const Plan &plan, const ExtractOptions &options,
             std::vector<std::string> &created, std::string &error) override {
    if (!util::makeDirectories(options.outputDir)) {
      error = "cannot make the directory " + options.outputDir;
      return false;
    }

    began = std::chrono::steady_clock::now();
    return writeWalkedTarballs(
        index, plan, options,
        [&](util::ThreadBudget &budget, util::OrderedPool &pool,
            std::string &walkError) {
          Feeder feeder(layout, budget, pool, index, plan);
          return platform::walkTree(layout.root, feeder, walkError);
        },
        created, files, bytes, error);
  }

  void report(Reporter &reporter) override {
    reporter.line(VERBOSE,
                  "  Directory: " + util::plural(files, "file", "files") +
                      ", " + util::formatBytes(bytes) + " of content, " +
                      util::formatSeconds(secondsSince(began)));
  }

private:
  const Layout &layout;
  const Index &index;
  uint64_t files;
  uint64_t bytes;
  std::chrono::steady_clock::time_point began;
};

} // unnamed namespace

bool processInstalled(const std::string &path, const RunOptions &options,
                      std::ostream &out, Reporter &report,
                      std::chrono::steady_clock::time_point started,
                      std::string &error) {
  Layout layout;

  if (!findLayout(path, layout, error))
    return false;

  if (layout.tools && !checkToolsPlatforms(options, path, error))
    return false;

  report.line(NORMAL, "Reading " + path + " (" +
                          (layout.tools ? "Command Line Tools" : "Xcode") +
                          ")");
  report.line(VERBOSE, "  SDKs are read from " + layout.root);

  Index index;
  index.label = layout.tools ? "the Command Line Tools" : std::string();
  // One chunk that holds all entries: the entries are numbered, not read from
  // a stream.
  archive::PbzxChunk chunk;
  chunk.size = uint64_t(1) << 62;
  index.chunks.push_back(chunk);
  index.firstHeader.assign(1, NoHeader);
  index.masks.assign(1, 0);
  std::string indexError;
  IndexBuilder builder(index, indexError);
  Indexer indexer(layout, builder.handler(), builder, indexError);
  const std::chrono::steady_clock::time_point begin =
      std::chrono::steady_clock::now();
  std::string walkError;
  const bool walked = platform::walkTree(layout.root, indexer, walkError);

  if (!walked || indexer.failed || builder.hasFailed()) {
    error = (walked ? indexError : walkError);
    error = path + ": " + error;
    return false;
  }

  index.apps.push_back(layout.app);
  report.line(VERBOSE,
              "  Index walk: " + util::plural(indexer.entries, "entry",
                                              "entries") +
                  " seen, " + util::formatSeconds(secondsSince(begin)));
  TreeWriter writer(layout, index);
  return runPlan(path, index, options, out, report, started, writer, error);
}

} // namespace extract
