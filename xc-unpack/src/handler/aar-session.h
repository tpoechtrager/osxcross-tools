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

#include <map>
#include <memory>
#include <vector>

#include "common/crypto/crypto.h"
#include "common/formats/archive/aar.h"
#include "handler/extract-session.h"
#include "handler/handler.h"
#include "handler/pending-links.h"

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

  // After the last piece: the status of the command. 'x' and 'cat' read the
  // data of hard links without data again, from the 'chunks' of 'source' that
  // hold the stream (see writePending()).
  Status finish(const archive::Source &source,
                const std::vector<archive::PbzxChunk> &chunks,
                const archive::ChunkDecoder *decoder);

  Action entry(const archive::AarEntry &entry) override;
  bool data(const archive::AarEntry &entry, const uint8_t *data,
            size_t size) override;
  bool entryEnd(const archive::AarEntry &entry) override;

private:
  // The records of one hard link cluster.
  struct Cluster {
    Cluster() : data(0), linked(false) {}

    LinkGroup group; // 'group' describes the first record with data
    size_t data;     // records with data
    bool linked;     // a selected link without data takes its data from here
  };

  bool writeLine(const archive::AarEntry &entry, const std::string &hash);
  bool writeText(const std::string &text);
  Action extractEntry(const archive::AarEntry &entry);
  // A selected or unselected regular file that has a hard link cluster.
  Action extractLink(const archive::AarEntry &entry, bool selected);
  // "cat": notes where the data of the hard link clusters is.
  bool noteCluster(const archive::AarEntry &entry);
  // "cat" of a link without data.
  bool catLink(const archive::Source &source,
               const std::vector<archive::PbzxChunk> &chunks,
               const archive::ChunkDecoder *decoder);
  bool finishLinks(const archive::Source &source,
                   const std::vector<archive::PbzxChunk> &chunks,
                   const archive::ChunkDecoder *decoder);

  Context &context;
  Mode mode;
  archive::AarReader reader;
  std::string wanted;
  bool found;
  bool finished;
  bool failed;
  bool linkWanted; // "cat" found a hard link without data
  uint64_t wantedCluster;
  bool hashing;
  bool partial;
  std::unique_ptr<crypto::Hasher> hasher;
  ExtractSession *extraction;
  unpack::Entry current;
  bool inFile;
  std::string extractError;
  std::map<uint64_t, Cluster> clusters;
};

} // namespace handler

#endif // XC_UNPACK_HANDLER_AAR_SESSION_H
