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
 *  exception for OpenSSL; see xc-unpack/COPYING.                      *
 ***********************************************************************/

#ifndef XC_UNPACK_HANDLER_HANDLER_H
#define XC_UNPACK_HANDLER_HANDLER_H

// What the commands do for each format. A Handler has one function for each
// command; the ones that the format does not support answer UNSUPPORTED.
// The wrapper formats (MacBinary, gzip-cpio, AEA) use the handler of what
// they contain.

#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "common/formats/archive/source.h"
#include "detect/detect.h"
#include "io/output.h"

namespace image {
class SparseImage;
}

namespace unpack {
class Progress;
}

namespace handler {

// The exit statuses of the program.
enum Status {
  OK = 0,
  FAILED = 1,
  // "ls" finished but could not read the content of some entries.
  PARTIAL = 2,
  UNKNOWN = 3,
  UNSUPPORTED = 4
};

// The default of --max-size: 64 GiB.
const uint64_t DefaultMaxSize = 64ull << 30;

struct Request {
  Request()
      : hasPath(false), hash(false), raw(false), verify(true),
        verifySignature(false), partition(0), hasVolume(false),
        threads(1), jobs(0), replace(false), inputKnown(false),
        maxSize(DefaultMaxSize) {}

  bool hasPath;
  std::string path;
  bool hash;   // ls -s
  bool raw;    // ls --raw
  bool verify; // false with --no-verify
  bool verifySignature; // --verify-signature
  size_t partition;
  // --volume: the name or number of an APFS volume.
  bool hasVolume;
  std::string volume;
  unsigned threads; // bench
  // The threads that decode AEA segments and pbzx chunks, and that read ahead
  // for "x" of a disk image (-j); 0: the processors, at most 8.
  unsigned jobs;
  // "x": the target directory (-C), the paths to extract (as splitName()
  // accepts them; none means all) and the limit for the data (--max-size).
  std::string directory;
  std::vector<std::string> selection;
  // -f: replace existing files and symbolic links of the target.
  bool replace;
  // The device and file number of the input file, and those of the symbolic
  // link that it was named through, if it was; "x" never replaces them.
  // 'inputKnown' is false if the input could not be identified.
  bool inputKnown;
  std::vector<std::pair<uint64_t, uint64_t> > input;
  uint64_t maxSize;
};

struct Context {
  Context(const archive::Source &source, const Request &request,
          io::Output &output)
      : source(&source), request(request), output(output),
        unsupportedCompression(false), progress(nullptr) {}

  const archive::Source *source;
  const Request &request;
  io::Output &output;
  // The reason, if a function does not return OK.
  std::string error;
  bool unsupportedCompression;
  // What "x" wrote ("Extracted ..."), also after a failure, and a note about
  // bits that were not set (or empty).
  std::string summary;
  std::string note;
  // Told how far "x" is; may be null.
  unpack::Progress *progress;
};

class Handler {
public:
  virtual ~Handler() {}

  virtual detect::Format format() const = 0;

  virtual Status info(Context &context);
  virtual Status list(Context &context);
  virtual Status cat(Context &context);
  virtual Status dump(Context &context);
  virtual Status bench(Context &context);
  virtual Status rsrc(Context &context);
  // Writes the entries (those of request.selection) into the directory
  // request.directory, which is created if it does not exist.
  virtual Status extract(Context &context);

protected:
  // What to do instead, for the message of an unsupported command.
  virtual std::string hint(const char *command) const;

  Status unsupported(Context &context, const char *command) const;
};

std::unique_ptr<Handler> createHandler(detect::Format format);

// The handler of a sparse image. The source of the context is the disk of
// 'image'.
std::unique_ptr<Handler> createSparseHandler(const image::SparseImage &image);

// The path as the commands compare it: without leading "./" and without
// trailing '/'.
std::string normalizePath(const std::string &path);

} // namespace handler

#endif // XC_UNPACK_HANDLER_HANDLER_H
