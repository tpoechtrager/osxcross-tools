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
#include "common/base/util/text.h"
#include "common/formats/extract/cpio-extraction.h"
#include "listing/listing.h"

namespace handler {

namespace {

std::string quote(const std::string &path) {
  return "'" + util::escape(path) + "'";
}

std::string severalData(const std::string &path) {
  return quote(path) + " is a hard link without data, but several entries of "
         "its cluster have data and it is not known which";
}

} // unnamed namespace

AarSession::AarSession(Context &context, Mode mode,
                       ExtractSession *extraction)
    : context(context), mode(mode), reader(*this),
      wanted(normalizePath(context.request.path)), found(false),
      finished(false), failed(false), linkWanted(false), wantedCluster(0),
      hashing(false), partial(false),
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

Status AarSession::finish(const archive::Source &source,
                          const std::vector<archive::PbzxChunk> &chunks,
                          const archive::ChunkDecoder *decoder) {
  if (failed)
    return FAILED;

  if (!reader.stopped() && !finished && !reader.finish(context.error))
    return FAILED;

  if (mode == CAT && !found) {
    context.error = "no such entry: " + context.request.path;
    return FAILED;
  }

  if (mode == CAT && linkWanted && !catLink(source, chunks, decoder))
    return FAILED;

  if (mode == EXTRACT) {
    context.output.notChecked("the contents of the entries (an Apple "
                              "Archive has no checksums)");

    if (!finishLinks(source, chunks, decoder))
      return FAILED;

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
  current = unpack::Entry();
  current.path = entry.path;
  current.hasMode = true;
  current.mode = entry.mode & 07777;
  current.hasMtime = entry.hasMtime;
  current.mtime = entry.mtimeSeconds;
  current.size = entry.size;
  current.link = entry.link;
  inFile = false;

  if (entry.isDirectory()) {
    current.type = unpack::Entry::DIRECTORY;
  } else if (entry.isSymlink()) {
    current.type = unpack::Entry::SYMLINK;
  } else if (entry.isRegular()) {
    current.type = unpack::Entry::FILE;
  } else {
    current.type = unpack::Entry::OTHER;
    current.kind = std::string("an entry of the type '") +
                   static_cast<char>(entry.type) + "'";
  }

  unpack::Extractor &extractor = extraction->extractor();
  bool selected = false;
  bool ok = extractor.scan(current, selected, extractError);

  if (ok && entry.isRegular() && entry.hasHardLinkCluster)
    return extractLink(entry, selected);

  if (ok && selected) {
    if (entry.isDirectory())
      ok = extractor.makeDirectory(current, extractError);
    else if (entry.isSymlink())
      ok = extractor.makeSymlink(current, extractError);
    else
      ok = extractor.beginFile(current, true, std::vector<unpack::Entry>(),
                               extractError);

    inFile = ok && entry.isRegular();
  }

  if (!ok) {
    failed = true;
    return STOP;
  }

  return inFile && entry.size > 0 ? READ_DATA : SKIP_DATA;
}

// As for cpio: the links without data get the data of the one record that
// has it, which can come before or after them, as hard links. A record with
// data of its own is compared with the first file written for the cluster and
// becomes a hard link to it if both are the same.
archive::AarHandler::Action AarSession::extractLink(
    const archive::AarEntry &entry, bool selected) {
  unpack::Extractor &extractor = extraction->extractor();
  const bool known = clusters.count(entry.hardLinkCluster) != 0;

  if (!known && (clusters.size() >= unpack::MaxCpioLinkGroups ||
                 !extractor.planLink(entry.path, extractError))) {
    if (extractError.empty())
      extractError = "the archive has too many hard link clusters";

    failed = true;
    return STOP;
  }

  Cluster &cluster = clusters[entry.hardLinkCluster];
  LinkGroup &group = cluster.group;
  bool ok = true;

  if (entry.hasData) {
    if (++cluster.data > 1 && cluster.linked) {
      extractError = severalData(entry.path);
      ok = false;
    } else if (cluster.data == 1) {
      group.path = entry.path;
      group.written = selected;
      group.dataOffset = entry.dataOffset;
      group.size = entry.size;
    }

    // The links that came before get their copies now.
    std::vector<unpack::Entry> links;

    if (ok && cluster.data == 1)
      links.swap(group.pending);

    if (ok && selected && links.empty() && !group.file.path.empty()) {
      ok = extractor.beginSameFile(group.file, current, extractError);
      inFile = ok;
    } else if (ok && (selected || !links.empty())) {
      if (group.file.path.empty()) {
        group.file = selected ? current : links.front();
        group.file.size = entry.size;
      }

      // The first pending link got the data of a record that is not selected:
      // the later links without data are links to it.
      if (!selected && !links.empty()) {
        group.path = links.front().path;
        group.written = true;
      }

      ok = extractor.beginFile(current, selected, links, extractError);
      inFile = ok;
    }
  } else if (selected) {
    cluster.linked = true;

    if (cluster.data > 1) {
      extractError = severalData(entry.path);
      ok = false;
    } else if (cluster.data == 1 && group.size == 0) {
      // Nothing to link or to read again.
      if (!group.file.path.empty() && group.file.size == 0 &&
          unpack::Extractor::canLink(group.file)) {
        ok = extractor.makeHardLink(group.file.path, current, extractError);
      } else {
        if (group.file.path.empty())
          group.file = current;

        ok = extractor.beginFile(current, true, std::vector<unpack::Entry>(),
                                 extractError);
        inFile = ok;
      }
    } else if (cluster.data == 1 && group.written &&
               unpack::Extractor::canLink(group.file)) {
      current.size = group.size;
      ok = extractor.makeHardLink(group.path, current, extractError);
    } else {
      ok = extractor.planLink(entry.path, extractError);

      if (ok)
        group.pending.push_back(current);
    }
  }

  if (!ok) {
    failed = true;
    return STOP;
  }

  return inFile && entry.size > 0 ? READ_DATA : SKIP_DATA;
}

bool AarSession::finishLinks(const archive::Source &source,
                             const std::vector<archive::PbzxChunk> &chunks,
                             const archive::ChunkDecoder *decoder) {
  std::vector<const LinkGroup *> groups;

  for (const auto &item : clusters) {
    const Cluster &cluster = item.second;

    if (cluster.group.pending.empty())
      continue;

    if (cluster.data == 0) {
      context.error = quote(cluster.group.pending.front().path) +
                      " is a hard link without data, and no entry of its "
                      "cluster has data";
      return false;
    }

    groups.push_back(&cluster.group);
  }

  return writePending(context, source, chunks, decoder, groups,
                      extraction->extractor());
}

bool AarSession::noteCluster(const archive::AarEntry &entry) {
  if (!entry.isRegular() || !entry.hasHardLinkCluster)
    return true;

  if (clusters.count(entry.hardLinkCluster) == 0 &&
      clusters.size() >= unpack::MaxCpioLinkGroups) {
    context.error = "the archive has too many hard link clusters";
    failed = true;
    return false;
  }

  Cluster &cluster = clusters[entry.hardLinkCluster];

  if (entry.hasData && ++cluster.data == 1) {
    cluster.group.path = entry.path;
    cluster.group.dataOffset = entry.dataOffset;
    cluster.group.size = entry.size;
  }

  return true;
}

bool AarSession::catLink(const archive::Source &source,
                         const std::vector<archive::PbzxChunk> &chunks,
                         const archive::ChunkDecoder *decoder) {
  const Cluster &cluster = clusters[wantedCluster];

  if (cluster.data == 0) {
    context.error = quote(context.request.path) +
                    " is a hard link without data, and no entry of its "
                    "cluster has data";
    return false;
  }

  if (cluster.data > 1) {
    context.error = severalData(context.request.path);
    return false;
  }

  return writeRange(context, source, chunks, decoder, cluster.group.dataOffset,
                    cluster.group.size);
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

  if (!noteCluster(entry))
    return STOP;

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

  // The record with the data can come later, so the whole stream is read.
  if (entry.hasHardLinkCluster && !entry.hasData) {
    linkWanted = true;
    wantedCluster = entry.hardLinkCluster;
    return SKIP_DATA;
  }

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

  if (found && !linkWanted && entry.isRegular())
    finished = true;

  return true;
}

} // namespace handler
