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

#ifndef XC_SDK_GEN_EXTRACT_OUTPUT_H
#define XC_SDK_GEN_EXTRACT_OUTPUT_H

// One tarball that is written: tar entries go through the xz encoder into a
// file.

#include <memory>
#include <string>

#include "archive/tar.h"
#include "common/platform/platform.h"
#include "compress/sink.h"
#include "compress/xz.h"
#include "extract/async-sink.h"

namespace extract {

// The bytes that can wait for the encoder of one tarball.
const size_t QueueBytes = 16u << 20;

class OutputFile {
public:
  OutputFile();
  ~OutputFile();

  OutputFile(const OutputFile &) = delete;
  OutputFile &operator=(const OutputFile &) = delete;

  // Creates the file. 'threads' is the number of workers of the xz encoder;
  // 'blockSize' 0 takes the one of the level.
  bool open(const std::string &path, int level, unsigned threads,
            uint64_t blockSize, std::string &error);

  archive::TarWriter &tar() { return *writer; }

  // Writes the end of the archive and closes the file. After an error the
  // file is closed as well.
  bool finish(std::string &error);

  // Closes the file without finishing it.
  void abandon();

  bool isOpen() const { return opened; }

private:
  class FileSink : public compress::Sink {
  public:
    explicit FileSink(platform::FileWriter &file) : file(file) {}
    bool write(const uint8_t *data, size_t size) override {
      return file.write(data, size);
    }

  private:
    platform::FileWriter &file;
  };

  class EncoderSink : public compress::Sink {
  public:
    explicit EncoderSink(compress::XzEncoder &encoder) : encoder(encoder) {}
    bool write(const uint8_t *data, size_t size) override {
      std::string error;
      return encoder.write(data, size, error);
    }

  private:
    compress::XzEncoder &encoder;
  };

  platform::FileWriter file;
  FileSink fileSink;
  compress::XzEncoder encoder;
  EncoderSink encoderSink;
  // The tar writer's output is queued and passed to the encoder by a thread.
  std::unique_ptr<AsyncSink> queue;
  std::unique_ptr<archive::TarWriter> writer;
  bool opened;
};

} // namespace extract

#endif // XC_SDK_GEN_EXTRACT_OUTPUT_H
