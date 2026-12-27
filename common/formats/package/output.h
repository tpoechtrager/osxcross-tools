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
 *  exception for OpenSSL; see common/COPYING.                         *
 ***********************************************************************/


#ifndef OSXCROSS_COMMON_FORMATS_PACKAGE_OUTPUT_H
#define OSXCROSS_COMMON_FORMATS_PACKAGE_OUTPUT_H

// What a program writes while it builds or signs a package: the temporary
// files of members, and the package itself, which appears only when it is
// complete.

#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "common/base/platform/platform.h"
#include "common/base/util/output-file.h"
#include "common/base/xml/element.h"
#include "common/crypto/crypto.h"
#include "common/formats/archive/xar-writer.h"
#include "common/formats/compress/sink.h"

namespace package {

// The bytes of a member, kept in a temporary file until the package is put
// together, with their SHA-1. The destructor deletes the file.
class StagedFile : public compress::Sink {
public:
  // 'block' holds back the signals that would end the program while the file
  // exists (write() fails once one is pending); it must outlive the object.
  explicit StagedFile(const platform::SignalBlock &block);
  ~StagedFile() override;
  StagedFile(const StagedFile &) = delete;
  StagedFile &operator=(const StagedFile &) = delete;

  // Creates a new file with a random name in 'directory'.
  bool create(const std::string &directory, std::string &error);

  bool write(const uint8_t *data, size_t size) override;

  // Closes the file; fails if something was not written.
  bool finish(std::string &error);

  uint64_t size() const { return length; }
  const std::string &sha1() const { return digest; }
  const std::string &getPath() const { return path; }

  // Writes the bytes to 'output'; call it after finish().
  bool copyTo(compress::Sink &output, std::string &error) const;

private:
  const platform::SignalBlock &block;
  platform::FileWriter writer;
  std::string path;
  std::unique_ptr<crypto::Hasher> hasher;
  uint64_t length;
  std::string digest;
  bool failed;
};

// A package, written through a util::OutputFile that is opened with the first
// data. From then on SIGINT, SIGTERM and SIGHUP are held back: the next write
// fails, and the signal ends the program once the temporary file is gone.
// Before the first data, while the time-stamp is requested, they end it at
// once. An existing file is replaced; the destination must not be one of the
// 'inputs' (device and file number).
class PackageOutput : public compress::Sink {
public:
  PackageOutput(const std::string &path,
                const std::vector<std::pair<uint64_t, uint64_t> > &inputs)
      : path(platform::normalizePath(path)), inputs(inputs), failed(false) {}

  bool write(const uint8_t *data, size_t size) override;

  // Renames the temporary file to the destination.
  bool commit(std::string &error);

  // Why the file could not be opened; empty otherwise.
  const std::string &getError() const { return error; }

private:
  std::string path;
  std::vector<std::pair<uint64_t, uint64_t> > inputs;
  // Released after 'file' is destroyed, which removes the temporary file.
  std::unique_ptr<platform::SignalBlock> block;
  util::OutputFile file;
  std::string error;
  bool failed;
};

// Finishes 'writer' and writes its archive to 'path' through a
// PackageOutput with these 'inputs'. 'toc' holds the <file> elements of the
// archive, 'time' is its <creation-time>.
bool writePackage(archive::XarWriter &writer, xml::Element toc, int64_t time,
                  const std::string &path,
                  const std::vector<std::pair<uint64_t, uint64_t> > &inputs,
                  std::string &error);

} // namespace package

#endif // OSXCROSS_COMMON_FORMATS_PACKAGE_OUTPUT_H
