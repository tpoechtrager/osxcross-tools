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

#ifndef XC_UNPACK_HANDLER_EXTRACT_SESSION_H
#define XC_UNPACK_HANDLER_EXTRACT_SESSION_H

// What the handlers of "x" share: the target directory, the extractor, and
// a sink that writes into the file that the extractor has open.

#include "common/base/platform/directory.h"
#include "common/formats/compress/sink.h"
#include "extract/extractor.h"
#include "handler/handler.h"

namespace handler {

class ExtractSession {
public:
  explicit ExtractSession(Context &context);

  // Creates the target directory, or checks that it is empty, and opens it.
  // False with the reason in the context if it is anything else. The
  // extractor can check the entries (scan()) before this is called; it needs
  // the directory for everything else.
  bool open();

  extract::Extractor &extractor() { return extracted; }

  // After the last entry: links, modes and times of directories. The status
  // of the command; the summary is in the context.
  Status finish();

private:
  Context &context;
  platform::Directory root;
  extract::Extractor extracted;
};

// The data of the file that the extractor has open goes to a Sink, for
// readers that write to one. The reason of a failure stays in 'error'.
class ExtractSink : public compress::Sink {
public:
  explicit ExtractSink(extract::Extractor &extractor)
      : extractor(extractor) {}

  bool write(const uint8_t *data, size_t size) override {
    return extractor.write(data, size, error);
  }

  std::string error;

private:
  extract::Extractor &extractor;
};

} // namespace handler

#endif // XC_UNPACK_HANDLER_EXTRACT_SESSION_H
