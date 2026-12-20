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

#include "handler/aar-session.h"

#include "common/base/util/bytes.h"
#include "listing/listing.h"

namespace handler {

AarSession::AarSession(Context &context, Mode mode,
                       ExtractSession *extraction)
    : context(context), mode(mode), reader(*this),
      wanted(normalizePath(context.request.path)), found(false),
      finished(false), failed(false), hashing(false), partial(false),
      extraction(extraction), inFile(false) {
  reader.start(0);
}

bool AarSession::feed(const uint8_t *data, size_t size) {
  const bool ok = reader.feed(data, size, context.error) && !failed;

  // The reader names a failed handler in general terms.
  if (!extractError.empty())
    context.error = extractError;

  return ok;
}

Status AarSession::finish() {
  if (failed)
    return FAILED;

  if (!reader.stopped() && !finished && !reader.finish(context.error))
    return FAILED;

  if (mode == CAT && !found) {
    context.error = "no such entry: " + context.request.path;
    return FAILED;
  }

  if (mode == EXTRACT) {
    context.output.notChecked("the contents of the entries (an Apple "
                              "Archive has no checksums)");
    return extraction->finish();
  }

  context.output.notChecked("the contents of the entries (an Apple Archive "
                            "has no checksums)");
  return partial ? PARTIAL : OK;
}

bool AarSession::writeText(const std::string &text) {
  if (context.output.write(reinterpret_cast<const uint8_t *>(text.data()),
                           text.size()))
    return true;

  context.error = "cannot write the output";
  failed = true;
  return false;
}

bool AarSession::writeLine(const archive::AarEntry &entry,
                           const std::string &hash) {
  listing::Entry line;
  line.path = entry.path;
  line.hasMode = true;
  line.mode = entry.mode;
  line.hasUid = line.hasGid = true;
  line.uid = entry.uid;
  line.gid = entry.gid;
  line.hasMtime = entry.hasMtime;
  line.mtime = entry.mtimeSeconds;
  line.link = entry.link;
  line.hash = hash;

  if (entry.isDirectory()) {
    line.type = listing::Entry::DIRECTORY;
  } else if (entry.isSymlink()) {
    line.type = listing::Entry::SYMLINK;
  } else if (entry.isRegular()) {
    line.type = listing::Entry::FILE;
    line.hasSize = true;
    line.size = entry.size;
  } else {
    line.type = listing::Entry::OTHER;
  }

  if (!listing::writeEntry(context.output, line, context.request.raw,
                           context.request.hash)) {
    context.error = "cannot write the output";
    failed = true;
    return false;
  }

  return true;
}

archive::AarHandler::Action AarSession::extractEntry(
    const archive::AarEntry &entry) {
  current = extract::Entry();
  current.path = entry.path;
  current.hasMode = true;
  current.mode = entry.mode & 07777;
  current.hasMtime = entry.hasMtime;
  current.mtime = entry.mtimeSeconds;
  current.size = entry.size;
  current.link = entry.link;
  inFile = false;

  if (entry.isDirectory()) {
    current.type = extract::Entry::DIRECTORY;
  } else if (entry.isSymlink()) {
    current.type = extract::Entry::SYMLINK;
  } else if (entry.isRegular()) {
    current.type = extract::Entry::FILE;
  } else {
    current.type = extract::Entry::OTHER;
    current.kind = std::string("an entry of the type '") +
                   static_cast<char>(entry.type) + "'";
  }

  extract::Extractor &extractor = extraction->extractor();
  bool selected = false;
  bool ok = extractor.scan(current, selected, extractError);

  if (ok && selected) {
    if (entry.isDirectory())
      ok = extractor.makeDirectory(current, extractError);
    else if (entry.isSymlink())
      ok = extractor.makeSymlink(current, extractError);
    else
      ok = extractor.beginFile(current, true, std::vector<extract::Entry>(),
                               extractError);

    inFile = ok && entry.isRegular();
  }

  if (!ok) {
    failed = true;
    return STOP;
  }

  return inFile && entry.size > 0 ? READ_DATA : SKIP_DATA;
}

archive::AarHandler::Action AarSession::entry(const archive::AarEntry &entry) {
  // The directory that the archive was made from (see aar.h): not an entry
  // of the tree.
  if (entry.path.empty())
    return SKIP_DATA;

  if (mode == EXTRACT)
    return extractEntry(entry);

  if (mode == LIST) {
    hashing = context.request.hash && entry.isRegular();

    if (hashing) {
      hasher = crypto::getBackend().createHasher(crypto::SHA1);
      return READ_DATA;
    }

    return writeLine(entry, std::string()) ? SKIP_DATA : STOP;
  }

  if (found || normalizePath(entry.path) != wanted)
    return SKIP_DATA;

  found = true;

  if (entry.isDirectory()) {
    context.error = "'" + entry.path + "' is a directory";
    failed = true;
    return STOP;
  }

  if (entry.isSymlink()) {
    writeText(entry.link + "\n");
    finished = true;
    return STOP;
  }

  if (!entry.isRegular()) {
    context.error = "'" + entry.path + "' is not a regular file";
    failed = true;
    return STOP;
  }

  hashing = false;
  return READ_DATA;
}

bool AarSession::data(const archive::AarEntry &, const uint8_t *data,
                      size_t size) {
  if (mode == EXTRACT)
    return extraction->extractor().write(data, size, extractError);

  if (mode == LIST) {
    hasher->update(data, size);
    return true;
  }

  if (!context.output.write(data, size)) {
    context.error = "cannot write the output";
    failed = true;
    return false;
  }

  return true;
}

bool AarSession::entryEnd(const archive::AarEntry &entry) {
  if (mode == EXTRACT) {
    if (!inFile)
      return true;

    inFile = false;
    return extraction->extractor().endFile(extractError);
  }

  if (mode == LIST) {
    // The line of an entry without a hash was written by entry().
    if (!hashing)
      return true;

    uint8_t digest[20];
    hasher->finish(digest);
    hashing = false;
    return writeLine(entry, util::toHex(digest, sizeof(digest)));
  }

  if (found && entry.isRegular())
    finished = true;

  return true;
}

} // namespace handler
