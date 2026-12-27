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


#include "common/formats/package/output.h"

#include <algorithm>
#include <cerrno>

#include "common/base/util/bytes.h"
#include "common/base/util/text.h"

namespace package {

namespace {

const size_t PieceSize = 1u << 20;
const int NameTries = 100;

} // unnamed namespace

StagedFile::StagedFile(const platform::SignalBlock &block)
    : block(block), length(0), failed(false) {}

StagedFile::~StagedFile() {
  writer.close();

  if (!path.empty())
    platform::removeFile(path);
}

bool StagedFile::create(const std::string &directory, std::string &error) {
  for (int i = 0; i < NameTries; ++i) {
    uint8_t random[8];

    if (!platform::getRandomBytes(random, sizeof(random))) {
      error = "cannot get random numbers";
      return false;
    }

    const std::string name =
        directory + "/.package-" + util::toHex(random, sizeof(random));

    if (writer.create(name, 0600)) {
      path = name;
      hasher = crypto::getBackend().createHasher(crypto::SHA1);
      return true;
    }

    if (errno != EEXIST)
      break;
  }

  error = "cannot create a temporary file in '" + directory +
          "': " + platform::getErrorMessage(errno);
  return false;
}

bool StagedFile::write(const uint8_t *data, size_t size) {
  if (failed || block.isPending() || !writer.write(data, size)) {
    failed = true;
    return false;
  }

  hasher->update(data, size);
  length += size;
  return true;
}

bool StagedFile::finish(std::string &error) {
  if (!writer.close() || failed || hasher == nullptr) {
    error = "cannot write '" + path + "'";
    return false;
  }

  uint8_t bytes[20];
  hasher->finish(bytes);
  digest = util::toHex(bytes, sizeof(bytes));
  return true;
}

bool StagedFile::copyTo(compress::Sink &output, std::string &error) const {
  platform::FileReader reader;

  if (!reader.open(path) || reader.getSize() != length) {
    error = "cannot read '" + path + "'";
    return false;
  }

  std::vector<uint8_t> buffer(PieceSize);
  // What is copied must be what was written: the file is read by its name.
  const std::unique_ptr<crypto::Hasher> check =
      crypto::getBackend().createHasher(crypto::SHA1);

  for (uint64_t done = 0; done < length;) {
    const size_t want =
        static_cast<size_t>(std::min<uint64_t>(buffer.size(), length - done));
    size_t count = 0;

    if (!reader.read(done, buffer.data(), want, count) || count != want) {
      error = "cannot read '" + path + "'";
      return false;
    }

    check->update(buffer.data(), count);

    if (!output.write(buffer.data(), count)) {
      error = "cannot write the output";
      return false;
    }

    done += count;
  }

  uint8_t bytes[20];
  check->finish(bytes);

  if (util::toHex(bytes, sizeof(bytes)) != digest) {
    error = "'" + path + "' changed while it was written";
    return false;
  }

  return true;
}

bool PackageOutput::write(const uint8_t *data, size_t size) {
  if (!block && !failed) {
    block.reset(new platform::SignalBlock);
    failed = !file.open(path, /*overwrite=*/true, inputs, error);
  }

  return !failed && !block->isPending() && file.write(data, size);
}

bool PackageOutput::commit(std::string &message) {
  return file.commit(message, block.get());
}

bool writePackage(archive::XarWriter &writer, xml::Element toc, int64_t time,
                  const std::string &path,
                  const std::vector<std::pair<uint64_t, uint64_t> > &inputs,
                  std::string &error) {
  xml::Element xar = archive::makeXarElement("xar");
  xar.children.push_back(std::move(toc));

  if (!writer.prepare(std::move(xar), archive::formatXarTime(time), error))
    return false;

  PackageOutput output(path, inputs);

  if (writer.write(output, error) && output.commit(error))
    return true;

  if (!output.getError().empty())
    error = output.getError();

  return false;
}

} // namespace package
