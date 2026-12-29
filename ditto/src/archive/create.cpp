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

#include "archive/create.h"

#include <cerrno>
#include <memory>

#include "archive/archive-output.h"
#include "common/base/platform/platform.h"
#include "common/base/util/file.h"
#include "common/base/util/output-file.h"
#include "common/formats/compress/bzip2.h"
#include "common/formats/compress/gzip.h"
#include "copy/copy.h"

namespace archive {

namespace {

class FileSink : public compress::Sink {
public:
  explicit FileSink(util::OutputFile &file) : file(file) {}

  bool write(const uint8_t *data, size_t size) override {
    return file.write(data, size);
  }

private:
  util::OutputFile &file;
};

class StreamSink : public compress::Sink {
public:
  explicit StreamSink(std::ostream &out) : out(out) {}

  bool write(const uint8_t *data, size_t size) override {
    out.write(reinterpret_cast<const char *>(data),
              static_cast<std::streamsize>(size));
    return out.good();
  }

private:
  std::ostream &out;
};

} // unnamed namespace

void createArchive(const program::Options &options, program::Console &console,
                   std::ostream &out) {
  const std::string source = copy::getSourcePath(options.sources.front());
  const std::string &destination = options.destination;
  platform::FileInfo info;

  if (!platform::getFileInfo(source, true, info)) {
    console.error("Cannot get the real path for source '" + source + "'");
    return;
  }

  const std::string path = util::getRealPath(source);
  const bool directory = info.type == platform::FILE_DIRECTORY;
  const bool toStandardOutput = destination == "-";
  util::OutputFile file;
  FileSink fileSink(file);
  StreamSink streamSink(out);
  compress::Sink *sink = &streamSink;
  std::string error;

  if (!toStandardOutput) {
    platform::FileInfo target;

    if (platform::getFileInfo(destination, true, target) &&
        target.type == platform::FILE_DIRECTORY) {
      console.systemError(destination, EISDIR);
      return;
    }

    // A source that is a file is not overwritten by its own archive.
    std::vector<std::pair<uint64_t, uint64_t> > inputs;

    if (!directory)
      inputs.push_back(std::make_pair(info.device, info.file));

    if (!util::makeDirectories(util::getDirName(
            platform::getAbsolutePath(destination)))) {
      console.systemError(destination, errno);
      return;
    }

    if (!file.open(destination, true, inputs, error)) {
      console.error(destination, error);
      return;
    }

    // An archive that is replaced keeps its mode.
    if (platform::getFileInfo(destination, false, target) &&
        target.type == platform::FILE_REGULAR &&
        !util::setMode(file.getTemporaryPath(), target.mode & 0777)) {
      console.systemError(destination, errno);
      return;
    }

    sink = &fileSink;
  }

  // A file is stored under its own name, also if the source is a link to it.
  const std::string name = util::getBaseName(path);

  std::string prefix;

  if (options.keepParent) {
    prefix = directory ? util::getBaseName(path)
                       : util::getBaseName(util::getDirName(path));

    if (prefix == "/")
      prefix.clear();
    else
      prefix += "/";
  }

  std::unique_ptr<compress::GzipStream> gzip;
  std::unique_ptr<compress::Bzip2Stream> bzip2;

  if (options.compression == program::GZIP) {
    gzip.reset(new compress::GzipStream(6, *sink));
    sink = gzip.get();
  } else if (options.compression == program::BZIP2) {
    bzip2.reset(new compress::Bzip2Stream(9, *sink));
    sink = bzip2.get();
  }

  std::unique_ptr<ArchiveOutput> output;
  ZipOutput *zip = nullptr;
  CpioOutput *cpio = nullptr;

  if (options.pkzip) {
    ZipOptions zipOptions;
    zipOptions.dittoStyle = true;
    zipOptions.level = options.level;
    zip = new ZipOutput(console, prefix, options.sequester, *sink,
                        zipOptions);
    output.reset(zip);
  } else {
    cpio = new CpioOutput(console, prefix, *sink);
    output.reset(cpio);
  }

  copy::Walker walker(options, &copy::Policy::archives, console, *output);

  // The archive and what it replaces are not part of it.
  platform::FileInfo written;

  if (!toStandardOutput) {
    if (platform::getFileInfo(file.getTemporaryPath(), false, written))
      walker.exclude(written.device, written.file);

    if (directory && platform::getFileInfo(destination, false, written))
      walker.exclude(written.device, written.file);
  }

  output->setSourceNames([&walker](const std::string &relative) {
    return walker.isArchived(relative);
  });
  walker.announceSource(source);

  if (directory) {
    walker.walkTree(path, source);
  } else {
    // CPIO starts with the directory of a file.
    if (cpio) {
      platform::TreeEntry parent;

      if (!platform::getTreeEntry(util::getDirName(path), true, parent) ||
          !cpio->addRoot(parent, error)) {
        console.error(source, error.empty() ? "cannot read its directory"
                                            : error);
        return;
      }
    }

    walker.walkFile(path, source, name);
  }

  // Without the whole source there is no archive.
  if (console.failed)
    return;

  if (zip && zip->isEmpty()) {
    console.error("No files for PKZip archive");
    return;
  }

  if (!output->finish(error) || (gzip && !gzip->finish(error)) ||
      (bzip2 && !bzip2->finish(error)) ||
      (!toStandardOutput && !file.commit(error)))
    console.error(destination, error);
}

} // namespace archive
