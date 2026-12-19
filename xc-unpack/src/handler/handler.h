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

#include <memory>
#include <string>

#include "common/formats/archive/source.h"
#include "detect/detect.h"
#include "io/output.h"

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

struct Request {
  Request()
      : hasPath(false), hash(false), raw(false), verify(true), partition(0),
        threads(1) {}

  bool hasPath;
  std::string path;
  bool hash;   // ls -s
  bool raw;    // ls --raw
  bool verify; // false with --no-verify
  size_t partition;
  unsigned threads;
};

struct Context {
  Context(const archive::Source &source, const Request &request,
          io::Output &output)
      : source(&source), request(request), output(output) {}

  const archive::Source *source;
  const Request &request;
  io::Output &output;
  // The reason, if a function does not return OK.
  std::string error;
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

protected:
  // What to do instead, for the message of an unsupported command.
  virtual std::string hint(const char *command) const;

  Status unsupported(Context &context, const char *command) const;
};

std::unique_ptr<Handler> createHandler(detect::Format format);

// The path as the commands compare it: without leading "./" and without
// trailing '/'.
std::string normalizePath(const std::string &path);

} // namespace handler

#endif // XC_UNPACK_HANDLER_HANDLER_H
