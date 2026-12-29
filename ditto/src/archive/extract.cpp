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
 *  exception for OpenSSL; see ditto/COPYING.                         *
 ***********************************************************************/

#include "archive/extract.h"

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <fstream>
#include <map>
#include <memory>

#include "archive/apple-doubles.h"
#include "common/base/platform/platform.h"
#include "common/base/util/file.h"
#include "common/formats/archive/cpio.h"
#include "common/formats/archive/file-source.h"
#include "common/formats/archive/stream-cpio.h"
#include "common/formats/archive/zip-reader.h"
#include "common/formats/extract/cpio-extraction.h"
#include "common/formats/extract/names.h"

namespace archive {

namespace {

const size_t BlockSize = 64 * 1024;

// A copy of a stream that can be read only once, in a file that only this
// process can reach.
class SpooledSource : public Source {
public:
  bool fill(std::istream &in, std::string &error) {
    if (!platform::createPrivateTemporaryFile(file)) {
      error = platform::getErrorMessage(errno);
      return false;
    }

    std::vector<char> block(BlockSize);

    while (in.good()) {
      in.read(block.data(), static_cast<std::streamsize>(block.size()));
      const size_t count = static_cast<size_t>(in.gcount());

      if (count && !file.write(length, block.data(), count)) {
        error = platform::getErrorMessage(errno);
        return false;
      }

      length += count;
    }

    if (in.bad()) {
      error = "cannot read the archive";
      return false;
    }

    return true;
  }

  uint64_t size() const override { return length; }

  bool read(uint64_t offset, uint8_t *buffer, size_t size,
            std::string &error) const override {
    size_t count = 0;

    if (!file.read(offset, buffer, size, count) || count != size) {
      error = "cannot read the copy of the archive";
      return false;
    }

    return true;
  }

private:
  mutable platform::FileUpdater file;
  uint64_t length = 0;
};

struct Input {
  std::string name;
  std::unique_ptr<Source> source; // null if it cannot be read
};

// One line of -V for a file.
void announceFile(program::Console &console, const std::string &name) {
  console.progress(2, "copying file " + name + " ... ");
}

void announceBytes(program::Console &console, const std::string &name,
                   uint64_t size) {
  console.progress(2, std::to_string(size) + " bytes for " + name);
}

// Forwards a CPIO archive without the entries that are merged.
class FilteringHandler : public CpioHandler {
public:
  FilteringHandler(CpioHandler &inner, const AppleDoubles &doubles,
                   program::Console *console)
      : inner(inner), doubles(doubles), console(console), forwarded(false) {}

  Action entry(const CpioEntry &e) override {
    forwarded = !doubles.isMerged(e.name);

    if (!forwarded)
      return SKIP_DATA;

    if (console && e.isRegular())
      announceFile(*console, e.name);

    return inner.entry(e);
  }

  bool data(const CpioEntry &e, const uint8_t *bytes, size_t size) override {
    return inner.data(e, bytes, size);
  }

  bool entryEnd(const CpioEntry &e) override {
    if (!forwarded)
      return true;

    if (!inner.entryEnd(e))
      return false;

    if (console && e.isRegular())
      announceBytes(*console, e.name, e.size);

    return true;
  }

private:
  CpioHandler &inner;
  const AppleDoubles &doubles;
  program::Console *console;
  bool forwarded;
};

// The first look at a CPIO archive: its entries and AppleDouble files.
class Survey : public CpioHandler {
public:
  explicit Survey(AppleDoubles &doubles) : doubles(doubles) {}

  Action entry(const CpioEntry &e) override {
    const unpack::Entry entry = unpack::cpioToEntry(e);

    if (++count > unpack::Limits().maxEntries) {
      error = "the archive has too many entries";
      return STOP;
    }

    doubles.note(e.name, entry.type, e.nlink > 1 ? e.dev : 0,
                 e.nlink > 1 ? e.ino : 0);
    bytes.clear();

    if (entry.type != unpack::Entry::FILE ||
        !AppleDoubles::isCandidate(e.name) || e.size > AppleDoubles::MaxSize)
      return SKIP_DATA;

    return READ_DATA;
  }

  bool data(const CpioEntry &, const uint8_t *data, size_t size) override {
    bytes.insert(bytes.end(), data, data + size);
    return true;
  }

  bool entryEnd(const CpioEntry &e) override {
    return bytes.empty() || doubles.keep(e.name, bytes, error);
  }

  std::string error;

private:
  AppleDoubles &doubles;
  std::vector<uint8_t> bytes;
  uint64_t count = 0;
};

class Extraction {
public:
  Extraction(const program::Options &options, program::Console &console)
      : options(options), console(console) {}

  void run(std::istream &in);

private:
  // Creates and opens a destination that was not there when the extractor
  // was made.
  bool openDestination(unpack::Extractor &extractor, std::string &error);
  bool extractZip(const Source &source, unpack::Extractor &extractor,
                  std::string &error);
  bool extractCpio(const Source &source, unpack::Extractor &extractor,
                   std::string &error);

  const program::Options &options;
  program::Console &console;
  platform::Directory root;
};

bool Extraction::openDestination(unpack::Extractor &extractor,
                                 std::string &error) {
  if (root.isOpen())
    return true;

  const std::string &path = options.destination;

  if (!util::makeDirectories(platform::getAbsolutePath(path)) ||
      !root.openRoot(util::getRealPath(path))) {
    error = path + ": " + platform::getErrorMessage(errno);
    return false;
  }

  return extractor.rootReady(error);
}

// Takes the data of an entry and drops it.
struct NullSink : compress::Sink {
  bool write(const uint8_t *, size_t) override { return true; }
};

struct ExtractorSink : compress::Sink {
  ExtractorSink(unpack::Extractor &extractor, std::string &error)
      : extractor(extractor), error(error) {}

  bool write(const uint8_t *data, size_t size) override {
    return extractor.write(data, size, error);
  }

  unpack::Extractor &extractor;
  std::string &error;
};

bool Extraction::extractZip(const Source &source,
                            unpack::Extractor &extractor,
                            std::string &error) {
  ZipReader reader;

  if (!reader.open(source, ZipLimits(), error))
    return false;

  if (!reader.gaps().empty()) {
    error = "damaged ZIP archive: " + reader.gaps().front();
    return false;
  }

  if (reader.entries().empty()) {
    error = "the ZIP archive has no entries";
    return false;
  }

  const std::vector<ZipEntry> &list = reader.entries();
  std::vector<unpack::Entry> entries(list.size());
  // The last entry of each name is extracted.
  std::map<std::string, size_t> last;

  for (size_t i = 0; i < list.size(); i++) {
    const ZipEntry &zip = list[i];
    unpack::Entry &entry = entries[i];
    entry.path = zip.name;
    entry.type = zip.type == ZIP_DIRECTORY ? unpack::Entry::DIRECTORY
                 : zip.type == ZIP_SYMLINK ? unpack::Entry::SYMLINK
                 : zip.type == ZIP_OTHER   ? unpack::Entry::OTHER
                                           : unpack::Entry::FILE;
    entry.hasMode = entry.hasMtime = true;
    // As Apple's tool, a mode without a file type counts as none.
    entry.mode = zip.hasType && (zip.mode & 0777) != 0 ? zip.mode
                 : entry.type == unpack::Entry::DIRECTORY ? 0755
                                                          : 0644;
    entry.mtime = zip.mtime;
    entry.size = entry.type == unpack::Entry::FILE ? zip.size : 0;

    if (!zip.unsupported.empty()) {
      error = zip.name + ": " + zip.unsupported;
      return false;
    }

    std::vector<std::string> components;
    std::string reason;

    // Bad names are reported by the extractor.
    if (!unpack::splitName(zip.name, components, reason))
      continue;

    const std::string path =
        unpack::joinName(components, components.size());
    const auto found = last.find(path);

    if (found != last.end() && entries[found->second].type != entry.type) {
      error = zip.name + ": two entries of different types have this name";
      return false;
    }

    last[path] = i;
  }

  // The total size is checked before any data is read.
  for (const unpack::Entry &entry : entries) {
    bool selected = false;

    if (!extractor.scan(entry, selected, error) ||
        (selected && !extractor.planBytes(entry, 1, error)))
      return false;
  }

  AppleDoubles doubles;
  const bool merge = options.policy.hasAppleDouble();

  for (size_t i = 0; i < list.size(); i++) {
    const ZipEntry &zip = list[i];
    unpack::Entry &entry = entries[i];

    if (entry.type == unpack::Entry::SYMLINK) {
      compress::MemorySink sink;

      if (zip.size > unpack::Limits().maxLinkTarget) {
        error = zip.name + ": the symbolic link target is too long";
        return false;
      }

      if (!reader.read(zip, sink, error))
        return false;

      entry.link.assign(sink.bytes.begin(), sink.bytes.end());
    } else if (merge && entry.type == unpack::Entry::FILE &&
               AppleDoubles::isCandidate(zip.name) &&
               zip.size <= AppleDoubles::MaxSize) {
      compress::MemorySink sink;

      if (!reader.read(zip, sink, error) ||
          !doubles.keep(zip.name, sink.bytes, error))
        return false;
    } else {
      NullSink sink;

      if (!reader.read(zip, sink, error))
        return false;
    }

    if (merge)
      doubles.note(zip.name, entry.type);
  }

  doubles.match();

  std::vector<bool> extracted(list.size(), false);

  for (const auto &item : last)
    extracted[item.second] = !doubles.isMerged(item.first);

  for (size_t i = 0; i < list.size(); i++) {
    const unpack::Entry &entry = entries[i];
    std::vector<std::string> components;
    std::string reason;

    // The root, which is the destination itself.
    if (unpack::splitName(entry.path, components, reason) &&
        components.empty())
      continue;

    if (extracted[i] &&
        (!extractor.checkDestination(entry, error) ||
         !extractor.planPath(entry, error) ||
         (entry.type == unpack::Entry::SYMLINK &&
          !extractor.planTarget(entry, error))))
      return false;
  }

  if (!openDestination(extractor, error))
    return false;

  extractor.startSecondPass();

  for (size_t i = 0; i < list.size(); i++) {
    const unpack::Entry &entry = entries[i];

    if (!extracted[i])
      continue;

    if (entry.type == unpack::Entry::DIRECTORY) {
      if (!extractor.makeDirectory(entry, error))
        return false;
    } else if (entry.type == unpack::Entry::SYMLINK) {
      if (!extractor.makeSymlink(entry, error))
        return false;
    } else {
      ExtractorSink sink(extractor, error);
      announceFile(console, entry.path);

      if (!extractor.beginFile(entry, true, std::vector<unpack::Entry>(),
                               error) ||
          !reader.read(list[i], sink, error) || !extractor.endFile(error))
        return false;

      announceBytes(console, entry.path, entry.size);
    }
  }

  return doubles.apply(root, extractor, console, error) &&
         extractor.finish(error);
}

bool Extraction::extractCpio(const Source &source,
                             unpack::Extractor &extractor,
                             std::string &error) {
  uint8_t magic[3] = {0};

  if (source.size() >= sizeof(magic) &&
      !source.read(0, magic, sizeof(magic), error))
    return false;

  const bool gzip = magic[0] == 0x1f && magic[1] == 0x8b;
  const bool bzip2 = memcmp(magic, "BZh", 3) == 0;

  const unpack::CpioFeed feed = [&](CpioHandler &handler,
                                    std::string &reason) {
    if (gzip || bzip2)
      return readCpioStream(gzip ? CPIO_GZIP : CPIO_BZIP2, source, handler,
                            reason);

    CpioReader reader(handler);
    std::vector<uint8_t> block(BlockSize);

    for (uint64_t at = 0; at < source.size() && !reader.finished();
         at += BlockSize) {
      const size_t size = static_cast<size_t>(
          std::min<uint64_t>(BlockSize, source.size() - at));

      if (!source.read(at, block.data(), size, reason) ||
          !reader.feed(block.data(), size, reason))
        return false;
    }

    if (!reader.finished()) {
      reason = "the archive is cut off";
      return false;
    }

    return true;
  };

  if (gzip && options.compression == program::BZIP2) {
    error = "cpio read error: bad file format";
    return false;
  }

  AppleDoubles doubles;

  if (options.policy.hasAppleDouble()) {
    Survey survey(doubles);

    if (!feed(survey, error) || !survey.error.empty()) {
      error = "cpio read error: " +
              (survey.error.empty() ? error : survey.error);
      return false;
    }

    doubles.match();
  }

  program::Console *log = nullptr;
  const unpack::CpioFeed filtered = [&](CpioHandler &handler,
                                        std::string &reason) {
    FilteringHandler filter(handler, doubles, log);

    if (feed(filter, reason))
      return true;

    reason = "cpio read error: " + reason;
    return false;
  };
  unpack::CpioExtraction extraction(extractor, filtered, "", 0);
  extraction.setPreflight();

  if (!extraction.scan(error) || !openDestination(extractor, error))
    return false;

  extractor.startSecondPass();
  log = &console;

  if (!extraction.write(error) ||
      !doubles.apply(root, extractor, console, error) ||
      !extractor.finish(error))
    return false;

  doubles.applyLinked(root, console);
  return true;
}

void Extraction::run(std::istream &in) {
  const std::string &destination = options.destination;
  platform::FileInfo info;
  const bool exists = platform::getFileInfo(destination, true, info);

  if (exists && info.type != platform::FILE_DIRECTORY) {
    console.systemError(destination, ENOTDIR);
    return;
  }

  // All archives are opened first, so that none of them is replaced by the
  // entries of an earlier one.
  std::vector<Input> inputs;
  std::vector<unpack::FileKey> identities;

  for (const std::string &name : options.sources) {
    Input input;
    input.name = name;
    std::string error;
    platform::FileInfo entry;

    if (name == "-") {
      std::unique_ptr<SpooledSource> spooled(new SpooledSource());

      if (spooled->fill(in, error))
        input.source = std::move(spooled);
    } else if (!platform::getFileInfo(name, true, entry)) {
      error = platform::getErrorMessage(errno);
    } else if (entry.type == platform::FILE_DIRECTORY) {
      error = platform::getErrorMessage(EISDIR);
    } else if (entry.type == platform::FILE_REGULAR) {
      std::unique_ptr<FileSource> file(new FileSource());
      platform::FileInfo link;
      uint64_t device = 0, number = 0;

      if (file->open(name, error) && file->getIdentity(device, number)) {
        identities.push_back(unpack::FileKey(device, number));

        if (platform::getFileInfo(name, false, link))
          identities.push_back(unpack::FileKey(link.device, link.file));

        input.source = std::move(file);
      }
    } else {
      // A pipe, for example of a process substitution.
      std::ifstream stream(name.c_str(), std::ios::binary);
      std::unique_ptr<SpooledSource> spooled(new SpooledSource());

      if (!stream)
        error = "cannot open the archive";
      else if (spooled->fill(stream, error))
        input.source = std::move(spooled);
    }

    if (!input.source)
      console.error(name, error);

    inputs.push_back(std::move(input));
  }

  for (const Input &input : inputs) {
    if (!input.source)
      continue;

    console.progress(options.verbosity > 1 ? 2 : 1,
                     (options.verbosity > 1 ? ">>> Copying " : "Copying ") +
                         input.name + " ");

    // A destination that does not exist yet is created when an archive was
    // checked.
    if (!root.isOpen() &&
        platform::getFileInfo(destination, true, info) &&
        !root.openRoot(util::getRealPath(destination))) {
      console.systemError(destination, errno);
      return;
    }

    unpack::Extractor extractor(root, unpack::Limits(),
                                std::vector<std::string>());
    extractor.setReplace(true);
    extractor.setExactModes(true);
    extractor.setImplicitDirectoryMode(0777);
    extractor.setInput(identities);
    std::string error;

    if (root.isOpen() && !extractor.rootReady(error)) {
      console.error(input.name, error);
      continue;
    }

    if (!(options.pkzip ? extractZip(*input.source, extractor, error)
                        : extractCpio(*input.source, extractor, error))) {
      extractor.abandon(error);
      console.error(input.name, error);
    }
  }
}

} // unnamed namespace

void extractArchives(const program::Options &options,
                     program::Console &console, std::istream &in) {
  Extraction(options, console).run(in);
}

} // namespace archive
