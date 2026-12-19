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

#ifndef XC_UNPACK_HANDLER_AAR_SESSION_H
#define XC_UNPACK_HANDLER_AAR_SESSION_H

// "ls", "cat <path>" and "x" on an Apple Archive stream that comes in pieces
// (from a file or from the segments of an AEA file).

#include <memory>

#include "common/crypto/crypto.h"
#include "common/formats/archive/aar.h"
#include "handler/extract-session.h"
#include "handler/handler.h"

namespace handler {

class AarSession : public archive::AarHandler {
public:
  enum Mode { LIST, CAT, EXTRACT };

  // 'extraction' is for EXTRACT: the target directory is open.
  AarSession(Context &context, Mode mode,
             ExtractSession *extraction = nullptr);

  // The next bytes of the stream. False, with the reason in the context, if
  // the stream or the output is wrong.
  bool feed(const uint8_t *data, size_t size);

  // The reader has what it needs: the entry of "cat" was written, or it
  // was refused.
  bool done() const { return finished || reader.stopped(); }

  // After the last piece: the status of the command.
  Status finish();

  Action entry(const archive::AarEntry &entry) override;
  bool data(const archive::AarEntry &entry, const uint8_t *data,
            size_t size) override;
  bool entryEnd(const archive::AarEntry &entry) override;

private:
  bool writeLine(const archive::AarEntry &entry, const std::string &hash);
  bool writeText(const std::string &text);
  Action extractEntry(const archive::AarEntry &entry);

  Context &context;
  Mode mode;
  archive::AarReader reader;
  std::string wanted;
  bool found;
  bool finished;
  bool failed;
  bool hashing;
  bool partial;
  std::unique_ptr<crypto::Hasher> hasher;
  ExtractSession *extraction;
  extract::Entry current;
  bool inFile;
  std::string extractError;
};

} // namespace handler

#endif // XC_UNPACK_HANDLER_AAR_SESSION_H
