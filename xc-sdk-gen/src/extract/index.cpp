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

#include "extract/index.h"

#include <algorithm>
#include <map>
#include <set>

#include "common/formats/archive/cpio.h"
#include "sdk/path.h"

namespace extract {

namespace {

const char *const ToolchainRoots[] = {"usr/lib/c++/v1", "usr/include/c++/v1",
                                      "usr/share/man"};

bool isBelow(const std::string &path, const std::string &root) {
  return path.size() > root.size() + 1 &&
         path.compare(0, root.size(), root) == 0 && path[root.size()] == '/';
}

// Builds the key of an SDK directory in 'out', which keeps its memory from
// one call to the next (the key is needed for each entry of an SDK).
const std::string &makeKey(std::string &out, const std::string &app,
                           const std::string &platform,
                           const std::string &name) {
  out.assign(app);
  out.push_back('\0');
  out.append(platform);
  out.push_back('\0');
  out.append(name);
  return out;
}

// The first entry of a group of hard links.
struct LinkGroup {
  uint64_t headerOffset;
  uint64_t dataOffset;
  uint64_t size;
  size_t firstChunk;
  size_t lastChunk;
  size_t spooled; // the index in the toolchain list, or npos
};

class IndexHandler : public archive::CpioHandler {
public:
  IndexHandler(Index &index, std::string &error)
      : index(index), error(error), chunk(0), failed(false), later(nullptr),
        spooling(false), linking(false), pendingGroup(nullptr) {
    for (const archive::PbzxChunk &c : index.chunks)
      starts.push_back(c.start);
  }

  Action entry(const archive::CpioEntry &e) override;
  bool data(const archive::CpioEntry &e, const uint8_t *bytes,
            size_t size) override;
  bool entryEnd(const archive::CpioEntry &e) override;

  bool hasFailed() const { return failed; }

  // The data of files of the toolchain that are hard links to others that
  // were not kept: the position of the data.
  struct Fetch {
    size_t item;
    uint64_t offset;
    uint64_t size;
  };

  std::vector<Fetch> fetches;

private:
  size_t chunkOf(uint64_t offset) const {
    return static_cast<size_t>(
        std::upper_bound(starts.begin(), starts.end(), offset) -
        starts.begin() - 1);
  }

  bool fail(const std::string &text) {
    if (!failed)
      error = text;

    failed = true;
    return false;
  }

  Index &index;
  std::string &error;
  std::vector<uint64_t> starts;
  std::map<std::string, size_t> directoryIndex;
  // The SDKs of which an entry came before any entry of their directory.
  std::set<std::string> early;
  size_t chunk;
  bool failed;
  // The groups of hard links by device and inode.
  std::map<std::pair<uint64_t, uint64_t>, LinkGroup> groups;
  // The group of the entry that is read, if it is not the first of it.
  LinkGroup *later;
  // The entry whose data is read: a symbolic link of an SDKs directory or an
  // entry of the toolchain.
  bool spooling;
  bool linking;
  std::string spoolData;
  SdkLink pendingLink;
  ToolchainItem pendingItem;
  LinkGroup *pendingGroup;
  bool seenNonDirectory = false;
  std::string previousBase;
  std::string keyBuffer;
};

archive::CpioHandler::Action IndexHandler::entry(const archive::CpioEntry &e) {
  spooling = false;
  linking = false;
  later = nullptr;

  // The first header that starts in each chunk. The offsets only grow.
  if (e.headerOffset >= starts.back() + index.chunks.back().size) {
    fail("the cpio archive reaches beyond the end of the Content");
    return STOP;
  }

  chunk = chunkOf(e.headerOffset);

  if (index.firstHeader[chunk] == NoHeader)
    index.firstHeader[chunk] = e.headerOffset;

  size_t endChunk = chunkOf(e.dataOffset + e.size > e.headerOffset
                                ? e.dataOffset + e.size - 1
                                : e.headerOffset);
  LinkGroup *group = nullptr;

  if (e.isRegular() && e.nlink > 1) {
    const std::pair<uint64_t, uint64_t> file(e.dev, e.ino);

    if (groups.size() >= MaxLinkGroups && !groups.count(file)) {
      fail("more hard-linked files than this tool handles");
      return STOP;
    }

    auto inserted = groups.insert(std::make_pair(file, LinkGroup()));
    group = &inserted.first->second;

    if (inserted.second) {
      group->headerOffset = e.headerOffset;
      group->dataOffset = e.dataOffset;
      group->size = e.size;
      group->firstChunk = chunk;
      group->lastChunk = endChunk;
      group->spooled = std::string::npos;
    } else {
      later = group;
    }
  }

  // The order of the archive, for the messages.
  if (e.isDirectory()) {
    if (seenNonDirectory)
      index.sortedByName = false;

    const std::string path = sdk::stripDotSlash(e.name);

    if (path.find('/') == std::string::npos && sdk::isAppName(path))
      index.apps.push_back(path);
  } else {
    const size_t base = e.name.rfind('/') + 1;

    if (seenNonDirectory && e.name.compare(base, std::string::npos,
                                           previousBase) < 0)
      index.sortedByName = false;

    previousBase.assign(e.name, base, std::string::npos);
    seenNonDirectory = true;
  }

  const sdk::Location location = sdk::classify(e.name);

  if (location.kind == sdk::Location::SDK_ENTRY) {
    if (location.rest.empty()) {
      if (e.isDirectory()) {
        if (index.directories.size() >= MaxSdkDirectories) {
          fail("more SDK directories than this tool handles");
          return STOP;
        }

        SdkDirectory directory;
        directory.app = location.app;
        directory.platform = location.platform;
        directory.name = location.sdk;
        const std::string &key =
            makeKey(keyBuffer, location.app, location.platform, location.sdk);

        // Its entries so far were not counted to it and would be left out.
        if (early.count(key)) {
          fail("entries of " + location.sdk + " come before its directory");
          return STOP;
        }

        directoryIndex[key] = index.directories.size();
        index.directories.push_back(directory);
        // The directory entry itself belongs to the SDK.
        index.masks[chunk] |= 1ull << (index.directories.size() - 1);
      } else if (e.isSymlink()) {
        if (index.links.size() >= MaxSdkLinks) {
          fail("more SDK aliases than this tool handles");
          return STOP;
        }

        if (e.size > MaxLinkTargetSize) {
          fail("the target of the symbolic link " + e.name + " has " +
               std::to_string(e.size) + " bytes, which is too long");
          return STOP;
        }

        pendingLink.app = location.app;
        pendingLink.platform = location.platform;
        pendingLink.name = location.sdk;
        pendingLink.target.clear();
        linking = true;
        return READ_DATA;
      }

      return SKIP_DATA;
    }

    auto it = directoryIndex.find(
        makeKey(keyBuffer, location.app, location.platform, location.sdk));

    if (it == directoryIndex.end()) {
      if (early.size() < MaxSdkDirectories)
        early.insert(keyBuffer);

      return SKIP_DATA;
    }

    SdkDirectory &directory = index.directories[it->second];

    if (later) {
      if (index.linkMembers.size() >= MaxLinkedNames) {
        fail("more hard links in the SDKs than this tool handles");
        return STOP;
      }

      // The data is with the first of the links, whose chunks are needed,
      // and not here.
      for (size_t c = later->firstChunk; c <= later->lastChunk; c++)
        index.masks[c] |= 1ull << it->second;

      LinkTarget target;
      target.directory = it->second;
      target.rest = location.rest;
      index.linkTargets[later->headerOffset].push_back(target);
      index.linkMembers.insert(e.headerOffset);
    } else {
      // The chunks from the header to the last byte of the data.
      for (size_t c = chunk; c <= endChunk; c++)
        index.masks[c] |= 1ull << it->second;
    }

    if (e.isRegular()) {
      directory.bytes += e.size;

      if (location.rest == "usr/include/c++/v1/version")
        directory.hasLibcxxVersion = true;
    }

    return SKIP_DATA;
  }

  if (location.kind == sdk::Location::TOOLCHAIN &&
      keptToolchainPath(location.rest, e.isDirectory()) &&
      (e.isDirectory() || e.isRegular() || e.isSymlink())) {
    // A later hard link gets the data of the first one, whatever size it
    // declares itself.
    const uint64_t kept = later ? later->size : e.size;

    if (kept > MaxToolchainBytes - index.toolchainBytes) {
      fail("the toolchain files for the SDKs are larger than expected");
      return STOP;
    }

    if (e.isSymlink() && e.size > MaxLinkTargetSize) {
      fail("the target of the symbolic link " + e.name + " has " +
           std::to_string(e.size) + " bytes, which is too long");
      return STOP;
    }

    index.toolchainBytes += kept;
    pendingItem = ToolchainItem();
    pendingItem.app = location.app;
    sdk::ToolchainEntry &t = pendingItem.entry;
    t.type = e.isDirectory() ? sdk::ToolchainEntry::DIRECTORY
                             : e.isSymlink() ? sdk::ToolchainEntry::SYMLINK
                                             : sdk::ToolchainEntry::FILE;
    t.path = location.rest;
    t.mode = e.mode & 07777;
    t.uid = e.uid;
    t.gid = e.gid;
    t.mtime = static_cast<int64_t>(e.mtime);
    t.linkWithoutData = e.linkWithoutData;
    spoolData.clear();
    spooling = true;
    pendingGroup = group;

    // The data of a later link is with the first one, which must have been
    // kept as well.
    if (later) {
      if (later->spooled == std::string::npos) {
        // The data is with a file that is not kept: it is fetched when the
        // whole archive was read.
        Fetch fetch;
        fetch.item = index.toolchain.size();
        fetch.offset = later->dataOffset;
        fetch.size = later->size;
        fetches.push_back(fetch);
      } else {
        pendingItem.entry.data = index.toolchain[later->spooled].entry.data;
      }

      return SKIP_DATA;
    }

    return e.isDirectory() ? SKIP_DATA : READ_DATA;
  }

  return SKIP_DATA;
}

bool IndexHandler::data(const archive::CpioEntry &, const uint8_t *bytes,
                        size_t size) {
  spoolData.append(reinterpret_cast<const char *>(bytes), size);
  return true;
}

bool IndexHandler::entryEnd(const archive::CpioEntry &) {
  if (linking) {
    pendingLink.target = spoolData;
    index.links.push_back(pendingLink);
    linking = false;
  }

  if (spooling) {
    sdk::ToolchainEntry &t = pendingItem.entry;

    if (t.type == sdk::ToolchainEntry::SYMLINK)
      t.link = spoolData;
    else if (t.type == sdk::ToolchainEntry::FILE && !later)
      t.data.assign(spoolData.begin(), spoolData.end());

    if (pendingGroup && !later)
      pendingGroup->spooled = index.toolchain.size();

    index.toolchain.push_back(pendingItem);
    spooling = false;
  }

  spoolData.clear();
  return true;
}

class IndexConsumer : public archive::ChunkConsumer {
public:
  explicit IndexConsumer(IndexHandler &handler)
      : handler(handler), reader(handler) {}

  bool beginRun(size_t, std::string &) override {
    reader.start(0);
    return true;
  }

  bool chunk(size_t, size_t, const std::vector<uint8_t> &data,
             std::string &error) override {
    if (!reader.feed(data.data(), data.size(), error)) {
      return false;
    }

    return !handler.hasFailed();
  }

  bool endRun(size_t, std::string &error) override {
    if (!reader.finished() && !handler.hasFailed()) {
      error = "the cpio archive in the Content has no end";
      return false;
    }

    return true;
  }

private:
  IndexHandler &handler;
  archive::CpioReader reader;
};

// Copies bytes of the decoded stream into entries of the toolchain.
class FetchConsumer : public archive::ChunkConsumer {
public:
  FetchConsumer(Index &index, const std::vector<IndexHandler::Fetch> &fetches,
                const std::vector<size_t> &chunkNumbers)
      : index(index), fetches(fetches), chunkNumbers(chunkNumbers), next(0) {}

  bool beginRun(size_t, std::string &) override { return true; }
  bool endRun(size_t, std::string &) override { return true; }

  bool chunk(size_t, size_t, const std::vector<uint8_t> &data,
             std::string &) override {
    const archive::PbzxChunk &c = index.chunks[chunkNumbers[next++]];

    for (const IndexHandler::Fetch &fetch : fetches) {
      uint64_t from = std::max(fetch.offset, c.start);
      uint64_t to = std::min(fetch.offset + fetch.size, c.start + c.size);

      if (from >= to)
        continue;

      std::vector<uint8_t> &out = index.toolchain[fetch.item].entry.data;

      if (out.size() < fetch.size)
        out.resize(static_cast<size_t>(fetch.size));

      std::copy(data.begin() + static_cast<long>(from - c.start),
                data.begin() + static_cast<long>(to - c.start),
                out.begin() + static_cast<long>(from - fetch.offset));
    }

    return true;
  }

private:
  Index &index;
  const std::vector<IndexHandler::Fetch> &fetches;
  const std::vector<size_t> &chunkNumbers;
  size_t next;
};

// Reads the data of the files in 'fetches' from the chunks that have it.
bool fetchData(const archive::Source &content,
               const std::vector<IndexHandler::Fetch> &fetches,
               unsigned threads, Index &index, archive::ChunkStats &stats,
               std::string &error) {
  if (fetches.empty())
    return true;

  std::set<size_t> needed;

  for (const IndexHandler::Fetch &fetch : fetches) {
    if (fetch.size == 0)
      continue;

    // The chunks that hold bytes of the data.
    for (size_t c = 0; c < index.chunks.size(); c++) {
      const archive::PbzxChunk &chunk = index.chunks[c];

      if (chunk.start + chunk.size > fetch.offset &&
          chunk.start < fetch.offset + fetch.size)
        needed.insert(c);
    }
  }

  std::vector<size_t> chunkNumbers(needed.begin(), needed.end());
  std::vector<archive::ChunkRun> runs;

  for (size_t c : chunkNumbers)
    runs.push_back(archive::ChunkRun(c, c));

  for (const IndexHandler::Fetch &fetch : fetches) {
    // The entry gets room for its data, also if no chunk is read for it.
    index.toolchain[fetch.item].entry.data.resize(
        static_cast<size_t>(fetch.size));
  }

  FetchConsumer consumer(index, fetches, chunkNumbers);
  return archive::decodeChunks(content, index.chunks, runs, threads, consumer,
                               stats, error);
}

} // unnamed namespace

bool keptToolchainPath(const std::string &rest, bool isDirectory) {
  for (size_t i = 0; i < 3; i++) {
    const std::string root = ToolchainRoots[i];

    if (isBelow(rest, root) || (rest == root && isDirectory))
      return true;
  }

  return false;
}

bool buildIndex(const archive::Source &content,
                const std::vector<archive::PbzxChunk> &chunks, unsigned threads,
                Index &index, archive::ChunkStats &stats, std::string &error) {
  index = Index();
  index.chunks = chunks;
  index.firstHeader.assign(chunks.size(), NoHeader);
  index.masks.assign(chunks.size(), 0);

  if (chunks.empty()) {
    error = "the Content has no chunks";
    return false;
  }

  IndexHandler handler(index, error);
  IndexConsumer consumer(handler);
  std::vector<archive::ChunkRun> runs;
  runs.push_back(archive::ChunkRun(0, chunks.size() - 1));
  std::string reason;

  if (!archive::decodeChunks(content, chunks, runs, threads, consumer, stats,
                             reason)) {
    // A failure that the handler found has its own message.
    if (!handler.hasFailed())
      error = reason;

    return false;
  }

  return fetchData(content, handler.fetches, threads, index, stats, error);
}

struct IndexBuilder::Impl {
  Impl(Index &index, std::string &error) : handler(index, error) {}

  IndexHandler handler;
};

IndexBuilder::IndexBuilder(Index &index, std::string &error)
    : impl(new Impl(index, error)) {}

IndexBuilder::~IndexBuilder() {}

archive::CpioHandler &IndexBuilder::handler() { return impl->handler; }

bool IndexBuilder::hasFailed() const { return impl->handler.hasFailed(); }

} // namespace extract
