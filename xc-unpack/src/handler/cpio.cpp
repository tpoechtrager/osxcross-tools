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

#include <algorithm>
#include <map>
#include <set>
#include <utility>
#include <vector>

#include "common/base/util/bytes.h"
#include "common/crypto/crypto.h"
#include "common/formats/archive/cpio.h"
#include "common/formats/archive/cpio-links.h"
#include "common/formats/archive/stream-cpio.h"
#include "handler/cpio.h"
#include "handler/extract-session.h"
#include "handler/handler.h"
#include "handler/stream.h"
#include "handler/xip.h"
#include "listing/listing.h"

namespace handler {

namespace {

// The most hard-linked files that "ls" remembers, to name the first link.
const size_t MaxLinkGroups = 1000000;
// The data of a link that only stands for the first link of its file (see
// ExtractScanner).
const char PlaceholderText[] = "NULLcanary";
const size_t PlaceholderSize = sizeof(PlaceholderText) - 1;
// The longest symbolic link target that is read.
const size_t MaxTargetSize = 65536;

// Feeds a plain cpio file, a gzip, xz or bzip2 stream of one or the Content
// of an Xcode .xip to the handler.
bool runCpio(Context &context, CpioKind kind, archive::CpioHandler &handler) {
  if (kind == XIP) {
    bool complete = false;
    return runXipCpio(context, handler, complete) &&
           verifyXipContent(context, complete);
  }

  if (kind == PBZX) {
    bool complete = false;
    return runPbzxCpio(context, *context.source, handler, complete);
  }

  if (kind == GZIP || kind == XZ || kind == BZIP2) {
    // The decoder writes a message even when the handler stopped it on
    // purpose, so the message of the handler must not be overwritten.
    std::string error;

    if (archive::readCpioStream(
            kind == XZ ? archive::CPIO_XZ
                       : kind == BZIP2 ? archive::CPIO_BZIP2
                                       : archive::CPIO_GZIP,
            *context.source, handler, error))
      return true;

    context.error = error;
    return false;
  }

  archive::CpioReader reader(handler);
  reader.start(0);
  std::vector<uint8_t> buffer(PieceSize);
  const archive::Source &source = *context.source;

  for (uint64_t position = 0;
       position < source.size() && !reader.stopped() && !reader.finished();) {
    const size_t part = static_cast<size_t>(
        std::min<uint64_t>(buffer.size(), source.size() - position));

    if (!source.read(position, buffer.data(), part, context.error) ||
        !reader.feed(buffer.data(), part, context.error))
      return false;

    position += part;
  }

  if (!reader.stopped() && !reader.finished()) {
    context.error = "the cpio archive ends without its trailer";
    return false;
  }

  return true;
}

bool writeText(Context &context, const std::string &text) {
  if (context.output.write(reinterpret_cast<const uint8_t *>(text.data()),
                           text.size()))
    return true;

  context.error = "cannot write the output";
  return false;
}

// "ls", first pass, for the new format: in it a hard link without data comes
// before the link that has it, so that the size (and with -s the hash) of the
// link is known only when the archive was read once. Notes the links and the
// hash of every entry that has links.
class ListScanner : public archive::CpioHandler {
public:
  ListScanner(archive::CpioLinks &links, bool hash)
      : links(links), hash(hash), failed(false), hashing(false) {}

  Action entry(const archive::CpioEntry &e) override {
    hashing = false;
    std::string error;

    if (!links.note(e, true, error)) {
      failed = true;
      return STOP;
    }

    if (hash && e.isRegular() && e.nlink > 1 && e.size > 0) {
      if (hashes.size() >= MaxLinkGroups) {
        failed = true;
        return STOP;
      }

      hasher = crypto::getBackend().createHasher(crypto::SHA1);
      hashing = true;
      return READ_DATA;
    }

    return SKIP_DATA;
  }

  bool data(const archive::CpioEntry &, const uint8_t *bytes,
            size_t size) override {
    hasher->update(bytes, size);
    return true;
  }

  bool entryEnd(const archive::CpioEntry &e) override {
    if (hashing) {
      uint8_t digest[20];
      hasher->finish(digest);
      hashes[e.headerOffset] = util::toHex(digest, sizeof(digest));
      hashing = false;
    }

    return true;
  }

  archive::CpioLinks &links;
  bool hash;
  bool failed;
  // The SHA-1 of the data, by the header offset of the entry.
  std::map<uint64_t, std::string> hashes;

private:
  bool hashing;
  std::unique_ptr<crypto::Hasher> hasher;
};

// "ls".
class Lister : public archive::CpioHandler {
public:
  // 'linked' and 'hashes' are from ListScanner, or null: the sizes are then
  // those that the headers have.
  Lister(Context &context, const archive::CpioLinks *linked,
         const std::map<uint64_t, std::string> *hashes)
      : context(context), failed(false), partial(false), hashing(false),
        linked(linked), hashes(hashes), carrierHash(nullptr) {}

  Action entry(const archive::CpioEntry &e) override {
    current = listing::Entry();
    current.path = e.name;
    current.hasMode = current.hasUid = current.hasGid = true;
    current.hasMtime = true;
    current.mode = e.mode;
    current.uid = e.uid;
    current.gid = e.gid;
    current.mtime = static_cast<int64_t>(e.mtime);
    target.clear();
    hashing = false;
    carrierHash = nullptr;

    if (e.isDirectory()) {
      current.type = listing::Entry::DIRECTORY;
    } else if (e.isSymlink()) {
      current.type = listing::Entry::SYMLINK;

      if (e.size > MaxTargetSize) {
        context.error = "a symbolic link target is too long";
        failed = true;
        return STOP;
      }
    } else if (e.isRegular()) {
      current.type = listing::Entry::FILE;
      current.hasSize = true;
      current.size = e.size;
      uint64_t groupSize = 0, carrier = 0;

      // A link without data is as large as the data of its carrier.
      if (linked != nullptr && linked->getDeferredSize(e, groupSize) &&
          linked->getDeferredCarrier(e, carrier)) {
        current.size = groupSize;

        if (hashes != nullptr) {
          const std::map<uint64_t, std::string>::const_iterator it =
              hashes->find(carrier);

          if (it != hashes->end())
            carrierHash = &it->second;
        }
      }

      if (e.nlink > 1 && links.size() < MaxLinkGroups) {
        const std::pair<uint64_t, uint64_t> key(e.dev, e.ino);
        std::map<std::pair<uint64_t, uint64_t>, std::string>::iterator it =
            links.find(key);

        if (it == links.end()) {
          links[key] = e.name;
        } else {
          current.type = listing::Entry::HARDLINK;
          current.link = it->second;
        }
      }
    } else {
      current.type = listing::Entry::OTHER;
    }

    if (e.isSymlink() && e.size > 0)
      return READ_DATA;

    if (context.request.hash && e.isRegular()) {
      hasher = crypto::getBackend().createHasher(crypto::SHA1);
      hashing = true;
      return READ_DATA;
    }

    return write() ? SKIP_DATA : STOP;
  }

  bool data(const archive::CpioEntry &e, const uint8_t *bytes,
            size_t size) override {
    if (e.isSymlink())
      target.append(reinterpret_cast<const char *>(bytes), size);
    else
      hasher->update(bytes, size);

    return true;
  }

  bool entryEnd(const archive::CpioEntry &e) override {
    if (e.isSymlink() && e.size > 0) {
      current.link = target;
    } else if (hashing) {
      uint8_t digest[20];
      hasher->finish(digest);
      current.hash = carrierHash != nullptr
                         ? *carrierHash
                         : util::toHex(digest, sizeof(digest));
      hashing = false;
    } else {
      return true;
    }

    return write();
  }

  Context &context;
  bool failed;
  bool partial;

private:
  bool write() {
    if (listing::writeEntry(context.output, current, context.request.raw,
                            context.request.hash))
      return true;

    context.error = "cannot write the output";
    failed = true;
    return false;
  }

  listing::Entry current;
  std::string target;
  bool hashing;
  std::unique_ptr<crypto::Hasher> hasher;
  std::map<std::pair<uint64_t, uint64_t>, std::string> links;
  const archive::CpioLinks *linked;
  const std::map<uint64_t, std::string> *hashes;
  const std::string *carrierHash;
};

// "cat <path>". In a "new" format archive the data of a hard-linked file is
// with the last link, so an empty link is read from the first link that
// has data, in a second pass.
class Catter : public archive::CpioHandler {
public:
  Catter(Context &context, const std::string &wanted)
      : context(context), wanted(wanted), found(false), done(false),
        failed(false), needCarrier(false), dev(0), ino(0), haveCarrier(false),
        carrier(0), useCarrier(false), reading(false) {}

  Action entry(const archive::CpioEntry &e) override {
    if (done && !needCarrier)
      return STOP;

    if (useCarrier) {
      // The link that has the data: the one found in the first pass, or the
      // first with data if the first pass did not see one (it comes before
      // the link that was asked for).
      const bool match = !done && (haveCarrier
                                       ? e.headerOffset == carrier
                                       : e.isRegular() && e.dev == dev &&
                                             e.ino == ino && e.size > 0);

      reading = match;
      return match ? READ_DATA : SKIP_DATA;
    }

    if (needCarrier) {
      if (!haveCarrier && e.isRegular() && e.dev == dev && e.ino == ino &&
          e.size > 0) {
        haveCarrier = true;
        carrier = e.headerOffset;
      }

      return SKIP_DATA;
    }

    if (found || normalizePath(e.name) != wanted)
      return SKIP_DATA;

    found = true;
    target.clear();

    if (e.isDirectory()) {
      context.error = "'" + e.name + "' is a directory";
      failed = true;
      return STOP;
    }

    if (e.isSymlink()) {
      if (e.size > MaxTargetSize) {
        context.error = "a symbolic link target is too long";
        failed = true;
        return STOP;
      }

      return READ_DATA;
    }

    if (!e.isRegular()) {
      context.error = "'" + e.name + "' is not a regular file";
      failed = true;
      return STOP;
    }

    if (e.size == 0 && e.nlink > 1) {
      needCarrier = true;
      dev = e.dev;
      ino = e.ino;
      return SKIP_DATA;
    }

    return READ_DATA;
  }

  bool data(const archive::CpioEntry &e, const uint8_t *bytes,
            size_t size) override {
    if (e.isSymlink()) {
      target.append(reinterpret_cast<const char *>(bytes), size);
      return true;
    }

    if (!context.output.write(bytes, size)) {
      context.error = "cannot write the output";
      failed = true;
      return false;
    }

    return true;
  }

  bool entryEnd(const archive::CpioEntry &e) override {
    if (useCarrier) {
      if (reading)
        done = true;

      return true;
    }

    if (found && !needCarrier && !done) {
      done = true;

      if (e.isSymlink())
        return writeText(context, target + "\n");
    }

    return true;
  }

  // After a pass: true if the data is with another link, which a second pass
  // reads.
  bool secondPass() const { return needCarrier; }

  void startSecondPass() {
    useCarrier = true;
    needCarrier = false;
    done = false;
  }

  Context &context;
  std::string wanted;
  bool found;
  bool done;
  bool failed;

private:
  bool needCarrier;
  uint64_t dev, ino;
  bool haveCarrier;
  uint64_t carrier;
  bool useCarrier;
  bool reading;
  std::string target;
};

class Counter : public archive::CpioHandler {
public:
  Counter() : files(0), directories(0), links(0), other(0), bytes(0) {}

  Action entry(const archive::CpioEntry &e) override {
    if (e.isRegular()) {
      files++;
      bytes += e.size;
    } else if (e.isDirectory()) {
      directories++;
    } else if (e.isSymlink()) {
      links++;
    } else {
      other++;
    }

    return SKIP_DATA;
  }

  size_t files, directories, links, other;
  uint64_t bytes;
};

// "x", first pass: checks all names and the selection, and notes the hard
// links. Nothing is written.
//
// In the cpio archives of an Xcode .xip only the first link of a file has the
// data. The other links have the size of the file, but their data is the
// bytes "NULLcanary" and zeros, which "cpio -i" of Apple replaces by a link.
// Such a link is noted as a link without data, so that it gets the data of
// the first one. The data of every other link is its own, as in other odc
// archives.
class ExtractScanner : public archive::CpioHandler {
public:
  ExtractScanner(extract::Extractor &extractor, archive::CpioLinks &links)
      : extractor(extractor), links(links), failed(false), probing(false),
        selected(false), probeOffset(0), probeMatches(true) {}

  Action entry(const archive::CpioEntry &e) override {
    selected = false;
    probing = false;
    failed = true;

    if (!extractor.scan(convert(e), selected, error))
      return STOP;

    // What exists in the target must not stop the extraction half way.
    if (selected && !extractor.checkDestination(convert(e), error))
      return STOP;

    if (selected && e.isSymlink() && e.size > MaxTargetSize) {
      error = "'" + listing::escape(e.name) +
              "': the symbolic link target is too long";
      return STOP;
    }

    // Is it a later link whose data is the placeholder?
    if (e.isRegular() && e.nlink > 1 && e.size >= PlaceholderSize &&
        !groups.insert(std::make_pair(e.dev, e.ino)).second) {
      probing = true;
      probeOffset = 0;
      probeMatches = true;
      failed = false;
      return READ_DATA;
    }

    if (!links.note(e, selected, error))
      return STOP;

    failed = false;
    return SKIP_DATA;
  }

  bool data(const archive::CpioEntry &, const uint8_t *bytes,
            size_t size) override {
    for (size_t i = 0; i < size && probeMatches; i++) {
      const uint64_t at = probeOffset + i;
      probeMatches = bytes[i] ==
                     (at < PlaceholderSize
                          ? static_cast<uint8_t>(PlaceholderText[at])
                          : 0);
    }

    probeOffset += size;
    return true;
  }

  bool entryEnd(const archive::CpioEntry &e) override {
    if (!probing)
      return true;

    probing = false;
    archive::CpioEntry noted = e;

    if (probeMatches)
      noted.size = 0;

    return links.note(noted, selected, error) || (failed = true, false);
  }

  static extract::Entry convert(const archive::CpioEntry &e) {
    return cpioToExtractEntry(e);
  }

  extract::Extractor &extractor;
  archive::CpioLinks &links;
  bool failed;
  std::string error;

private:
  bool probing;
  bool selected;
  uint64_t probeOffset;
  bool probeMatches;
  // The (device, inode) of the files that have a link already.
  std::set<std::pair<uint64_t, uint64_t> > groups;
};

// "x", second pass: writes the entries. A link without data gets its data
// when the link that has it is read.
class ExtractWriter : public archive::CpioHandler {
public:
  ExtractWriter(extract::Extractor &extractor, const archive::CpioLinks &links)
      : extractor(extractor), links(links), failed(false), inFile(false),
        isLink(false) {}

  Action entry(const archive::CpioEntry &e) override {
    current = ExtractScanner::convert(e);
    inFile = isLink = false;
    target.clear();
    bool selected = false;

    if (!extractor.scan(current, selected, error))
      return stop();

    if (e.isRegular()) {
      const archive::CpioLinkAction action = links.action(e, selected);

      if (action.defer || !action.readData)
        return SKIP_DATA;

      std::vector<extract::Entry> copies;

      if (action.group != nullptr) {
        for (size_t i = 0; i < action.group->names.size(); i++) {
          extract::Entry copy = current;
          copy.path = action.group->names[i];
          copy.mode = action.group->modes[i] & 07777;
          copy.mtime = static_cast<int64_t>(action.group->mtimes[i]);
          copy.size = action.group->size;
          copies.push_back(copy);
        }
      }

      if (!extractor.beginFile(current, action.writeHere, copies, error))
        return stop();

      inFile = true;
      return e.size > 0 ? READ_DATA : SKIP_DATA;
    }

    if (!selected)
      return SKIP_DATA;

    if (e.isDirectory()) {
      if (!extractor.makeDirectory(current, error))
        return stop();

      return SKIP_DATA;
    }

    if (e.isSymlink()) {
      isLink = true;
      return READ_DATA;
    }

    return SKIP_DATA;
  }

  bool data(const archive::CpioEntry &, const uint8_t *bytes,
            size_t size) override {
    if (isLink) {
      target.append(reinterpret_cast<const char *>(bytes), size);
      return true;
    }

    return extractor.write(bytes, size, error) || (failed = true, false);
  }

  bool entryEnd(const archive::CpioEntry &) override {
    if (inFile) {
      inFile = false;

      if (!extractor.endFile(error))
        return (failed = true, false);
    }

    if (isLink) {
      isLink = false;
      current.link = target;

      if (!extractor.makeSymlink(current, error))
        return (failed = true, false);
    }

    return true;
  }

  extract::Extractor &extractor;
  const archive::CpioLinks &links;
  bool failed;
  std::string error;

private:
  Action stop() {
    failed = true;
    return STOP;
  }

  extract::Entry current;
  bool inFile;
  bool isLink;
  std::string target;
};

class CpioFormatHandler : public Handler {
public:
  explicit CpioFormatHandler(CpioKind kind)
      : kind(kind), compressed(kind == GZIP || kind == XZ || kind == BZIP2) {}

  detect::Format format() const override {
    switch (kind) {
    case XIP:
      return detect::XIP;
    case PBZX:
      return detect::PBZX;
    case GZIP:
      return detect::GZIP_CPIO;
    case XZ:
      return detect::XZ_CPIO;
    case BZIP2:
      return detect::BZIP2_CPIO;
    default:
      return detect::CPIO;
    }
  }

  Status info(Context &context) override;
  Status list(Context &context) override;
  Status cat(Context &context) override;
  Status extract(Context &context) override;

private:
  // The compression of a gzip, xz or bzip2 stream.
  detect::Compression compression() const {
    return kind == XZ      ? detect::COMPRESSION_XZ
           : kind == BZIP2 ? detect::COMPRESSION_BZIP2
                           : detect::COMPRESSION_GZIP;
  }

  // The first bytes of the cpio archive: the magic of its variant.
  size_t head(Context &context, uint8_t *magic, size_t size) {
    size_t count = 0;

    if (kind == PBZX)
      pbzxHead(*context.source, magic, size, count, context.error);
    else if (compressed)
      detect::decodedHead(*context.source, compression(), magic, size, count);
    else if (context.source->size() >= size &&
             context.source->read(0, magic, size, context.error))
      count = size;

    return count;
  }

  CpioKind kind;
  bool compressed;
};

Status CpioFormatHandler::info(Context &context) {
  if (kind == XIP)
    return xipInfo(context);

  uint8_t magic[6] = {0, 0, 0, 0, 0, 0};
  const size_t count = head(context, magic, sizeof(magic));
  Counter counter;

  if (!runCpio(context, kind, counter))
    return FAILED;

  const std::string variant(reinterpret_cast<const char *>(magic), count);
  const char *name = variant == "070707"   ? "odc"
                     : variant == "070701" ? "newc"
                     : variant == "070702" ? "newc with checksums (crc)"
                                        : "unknown";
  io::Output &out = context.output;
  const std::string prefix =
      compressed ? std::string(compressionName(compression())) + "-compressed "
                 : std::string();
  out.print("format: %scpio archive\n", prefix.c_str());
  out.print("variant: %s\n", name);
  out.print("entries: %llu files, %llu directories, %llu symbolic links, "
            "%llu other; %llu bytes of file data\n",
            io::number(counter.files), io::number(counter.directories),
            io::number(counter.links), io::number(counter.other),
            io::number(counter.bytes));
  out.checked("the structure of the whole archive, up to the trailer");

  if (compressed)
    out.checked(compressionChecks(compression()));

  if (variant == "070702")
    out.notChecked("the checksums of the entries (crc variant)");

  return OK;
}

Status CpioFormatHandler::list(Context &context) {
  // In the new format a link without data shows the size of its data. That
  // takes a first pass; the old format has the data with every link. If the
  // first pass does not work (a damaged archive, too many links, links that
  // cannot be told apart), the sizes are those of the headers.
  uint8_t magic[6] = {0, 0, 0, 0, 0, 0};
  const size_t count = head(context, magic, sizeof(magic));
  const std::string variant(reinterpret_cast<const char *>(magic), count);
  archive::CpioLinks links(MaxLinkGroups, MaxLinkGroups);
  ListScanner scanner(links, context.request.hash);
  bool resolved = false;

  if (variant == "070701" || variant == "070702") {
    std::string error = context.error;
    Context quiet(*context.source, context.request, context.output);
    resolved = runCpio(quiet, kind, scanner) && !scanner.failed &&
               links.finish(error);
  }

  Lister lister(context, resolved ? &links : nullptr,
                resolved ? &scanner.hashes : nullptr);

  if (!runCpio(context, kind, lister))
    return FAILED;

  context.output.notChecked("the contents of the entries");
  return lister.failed ? FAILED : OK;
}

Status CpioFormatHandler::cat(Context &context) {
  if (!context.request.hasPath) {
    if (kind == XIP)
      return xipStream(context);

    if (kind == PBZX)
      return streamPbzx(context, *context.source) ? OK : FAILED;

    if (!compressed) {
      context.error = "cpio archives need a path (see 'ls')";
      return FAILED;
    }

    // The decoded stream.
    if (!decodeCompressed(compression(), *context.source, context.output.out,
                          context.error))
      return FAILED;

    context.output.checked(compressionChecks(compression()));
    return OK;
  }

  Catter catter(context, normalizePath(context.request.path));

  if (!runCpio(context, kind, catter) || catter.failed)
    return FAILED;

  if (!catter.found) {
    context.error = "no such entry: " + context.request.path;
    return FAILED;
  }

  if (catter.secondPass()) {
    catter.startSecondPass();

    if (!runCpio(context, kind, catter) || catter.failed)
      return FAILED;
  }

  context.output.notChecked("the contents of the entries");
  return OK;
}

Status CpioFormatHandler::extract(Context &context) {
  if (kind == XIP)
    return xipExtract(context);

  if (kind == PBZX)
    return pbzxExtract(context);

  ExtractSession session(context);
  archive::CpioLinks links(MaxLinkGroups, MaxLinkGroups);
  ExtractScanner scanner(session.extractor(), links);

  // The first pass checks every name and finds the hard links before
  // anything is written. It also checks the selected entries against what
  // the target has, so that an existing name stops it before the target is
  // created or changed.
  if (!session.openExisting())
    return FAILED;

  if (!runCpio(context, kind, scanner) || scanner.failed) {
    if (scanner.failed)
      context.error = scanner.error;

    return FAILED;
  }

  if (!links.finish(context.error) ||
      !session.extractor().checkSelection(context.error) || !session.create())
    return FAILED;

  session.extractor().startSecondPass();
  ExtractWriter writer(session.extractor(), links);

  if (!runCpio(context, kind, writer) || writer.failed) {
    if (writer.failed)
      context.error = writer.error;

    return FAILED;
  }

  context.output.notChecked("the contents of the entries");

  if (compressed)
    context.output.checked(compressionChecks(compression()));

  return session.finish();
}

} // unnamed namespace

extract::Entry cpioToExtractEntry(const archive::CpioEntry &e) {
  extract::Entry entry;
  entry.path = e.name;
  entry.hasMode = entry.hasMtime = true;
  entry.mode = e.mode & 07777;
  entry.mtime = static_cast<int64_t>(e.mtime);
  entry.size = e.size;

  switch (e.mode & 0170000) {
  case 0040000:
    entry.type = extract::Entry::DIRECTORY;
    break;
  case 0100000:
    entry.type = extract::Entry::FILE;
    break;
  case 0120000:
    entry.type = extract::Entry::SYMLINK;
    break;
  default:
    entry.type = extract::Entry::OTHER;
    entry.kind = (e.mode & 0170000) == 0010000   ? "a FIFO"
                 : (e.mode & 0170000) == 0020000 ? "a character device"
                 : (e.mode & 0170000) == 0060000 ? "a block device"
                 : (e.mode & 0170000) == 0140000 ? "a socket"
                                                 : "an entry of an "
                                                   "unknown type";
    break;
  }

  return entry;
}

std::unique_ptr<Handler> createCpioHandler(CpioKind kind) {
  return std::unique_ptr<Handler>(new CpioFormatHandler(kind));
}

std::unique_ptr<Handler> createXipHandler() {
  return createCpioHandler(XIP);
}

} // namespace handler
