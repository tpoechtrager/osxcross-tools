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
#include <cstring>
#include <map>
#include <set>
#include <utility>
#include <vector>

#include "common/base/util/text.h"
#include "common/base/util/bytes.h"
#include "common/crypto/crypto.h"
#include "common/formats/archive/cpio.h"
#include "common/formats/archive/cpio-links.h"
#include "common/formats/archive/stream-cpio.h"
#include "common/formats/extract/segments.h"
#include "common/formats/extract/cpio-extraction.h"
#include "common/formats/extract/names.h"
#include "handler/cpio.h"
#include "handler/extract-session.h"
#include "handler/handler.h"
#include "handler/stream.h"
#include "handler/xip.h"
#include "listing/listing.h"

namespace handler {

namespace {

// The most hard-linked files that "ls" remembers, to name the first link.
const size_t MaxLinkGroups = unpack::MaxCpioLinkGroups;
// The longest symbolic link target that is read.
const size_t MaxTargetSize = unpack::MaxCpioTargetSize;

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

// "cat <path>". A link without data is read from the link that has it, in a
// second pass: in a "new" format archive an empty link from the first link
// that has data, and a later link whose data is the placeholder from the
// first link.
class Catter : public archive::CpioHandler {
public:
  Catter(Context &context, const std::string &wanted)
      : context(context), wanted(wanted), found(false), done(false),
        failed(false), needCarrier(false), dev(0), ino(0), haveCarrier(false),
        carrier(0), useCarrier(false), reading(false), probing(false),
        probed(0), carrierSize(0) {}

  Action entry(const archive::CpioEntry &e) override {
    if ((done && !needCarrier) || (needCarrier && haveCarrier))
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

    if (found)
      return SKIP_DATA;

    const bool linked = e.isRegular() && e.nlink > 1;
    const std::pair<uint64_t, uint64_t> key(e.dev, e.ino);

    if (normalizePath(e.name) != wanted) {
      if (linked && firstLinks.size() < MaxLinkGroups)
        firstLinks.insert(
            std::make_pair(key, std::make_pair(e.headerOffset, e.size)));

      return SKIP_DATA;
    }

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

    if (linked && e.size >= unpack::CpioPlaceholderSize) {
      const auto first = firstLinks.find(key);

      if (first != firstLinks.end()) {
        probing = true;
        probed = 0;
        carrier = first->second.first;
        carrierSize = first->second.second;
      }
    }

    return READ_DATA;
  }

  bool data(const archive::CpioEntry &e, const uint8_t *bytes,
            size_t size) override {
    if (e.isSymlink()) {
      target.append(reinterpret_cast<const char *>(bytes), size);
      return true;
    }

    if (probing)
      return probe(bytes, size);

    return write(bytes, size);
  }

  bool entryEnd(const archive::CpioEntry &e) override {
    if (useCarrier) {
      if (reading)
        done = true;

      return true;
    }

    if (probing) {
      probing = false;

      // Everything was the placeholder.
      if (carrierSize != e.size) {
        context.error = "'" + e.name + "' is a hard link to a file of "
                        "another size";
        failed = true;
        return false;
      }

      needCarrier = haveCarrier = true;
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
  bool write(const uint8_t *bytes, size_t size) {
    if (context.output.write(bytes, size))
      return true;

    context.error = "cannot write the output";
    failed = true;
    return false;
  }

  // 'probed' bytes so far are those of the placeholder and are held back. A
  // byte that differs shows that the data is the link's own.
  bool probe(const uint8_t *bytes, size_t size) {
    size_t i = 0;

    while (i < size &&
           bytes[i] == (probed < unpack::CpioPlaceholderSize
                            ? static_cast<uint8_t>(
                                  unpack::CpioPlaceholder[probed])
                            : 0)) {
      i++;
      probed++;
    }

    if (i == size)
      return true;

    probing = false;
    const uint64_t text =
        std::min<uint64_t>(probed, unpack::CpioPlaceholderSize);

    if (!write(reinterpret_cast<const uint8_t *>(unpack::CpioPlaceholder),
               static_cast<size_t>(text)))
      return false;

    const std::vector<uint8_t> zeros(65536, 0);

    for (uint64_t left = probed - text; left > 0;) {
      const size_t part =
          static_cast<size_t>(std::min<uint64_t>(left, zeros.size()));

      if (!write(zeros.data(), part))
        return false;

      left -= part;
    }

    return write(bytes + i, size - i);
  }

  bool needCarrier;
  uint64_t dev, ino;
  bool haveCarrier;
  uint64_t carrier;
  bool useCarrier;
  bool reading;
  bool probing;
  uint64_t probed;
  uint64_t carrierSize;
  // The header offset and size of the first link of each file.
  std::map<std::pair<uint64_t, uint64_t>, std::pair<uint64_t, uint64_t> >
      firstLinks;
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

// The entries of the cpio archive of 'part'. A failure is in the context
// and in 'error'.
unpack::CpioFeed makeFeed(Context &context, const CpioPart &part) {
  const CpioKind kind = part.kind;
  const unpack::CpioFeed feed = [&context, kind](archive::CpioHandler &handler,
                                                 std::string &error) {
    if (runCpio(context, kind, handler))
      return true;

    error = context.error;
    return false;
  };

  return part.segmented ? unpack::joinSegments(feed) : feed;
}

// Feeds the cpio archive of 'part' to the handler.
bool runPart(Context &context, const CpioPart &part,
             archive::CpioHandler &handler) {
  std::string fed;

  if (part.prefix.empty())
    return makeFeed(context, part)(handler, fed);

  std::string error;
  unpack::CpioPrefixHandler prefixed(handler, part.prefix, part.mtime,
                                     error);

  if (!makeFeed(context, part)(prefixed, fed))
    return false;

  if (!error.empty()) {
    context.error = error;
    return false;
  }

  prefixed.finish();
  return true;
}

// The first bytes of the cpio archive: the magic of its variant.
size_t cpioHead(Context &context, CpioKind kind, uint8_t *magic,
                size_t size) {
  size_t count = 0;

  if (kind == PBZX)
    pbzxHead(*context.source, magic, size, count, context.error,
             context.unsupportedCompression);
  else if (kind == GZIP)
    detect::decodedHead(*context.source, detect::COMPRESSION_GZIP, magic,
                        size, count);
  else if (kind == XZ)
    detect::decodedHead(*context.source, detect::COMPRESSION_XZ, magic, size,
                        count);
  else if (kind == BZIP2)
    detect::decodedHead(*context.source, detect::COMPRESSION_BZIP2, magic,
                        size, count);
  else if (context.source->size() >= size &&
           context.source->read(0, magic, size, context.error))
    count = size;

  return count;
}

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
  Status bench(Context &context) override {
    return kind == XIP ? xipBench(context) : Handler::bench(context);
  }

private:
  // The compression of a gzip, xz or bzip2 stream.
  detect::Compression compression() const {
    return kind == XZ      ? detect::COMPRESSION_XZ
           : kind == BZIP2 ? detect::COMPRESSION_BZIP2
                           : detect::COMPRESSION_GZIP;
  }

  CpioKind kind;
  bool compressed;
};

Status CpioFormatHandler::info(Context &context) {
  if (kind == XIP)
    return xipInfo(context);

  uint8_t magic[6] = {0, 0, 0, 0, 0, 0};
  const size_t count = cpioHead(context, kind, magic, sizeof(magic));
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
  return listCpio(context, *context.source, CpioPart(kind));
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

  return catCpio(context, *context.source, CpioPart(kind),
                 context.request.path);
}

Status CpioFormatHandler::extract(Context &context) {
  if (kind == XIP)
    return xipExtract(context);

  ExtractSession session(context);
  CpioExtraction extraction(context, *context.source, CpioPart(kind),
                            session.extractor());

  // The first pass checks every name and finds the hard links before
  // anything is written. It also checks the selected entries against what
  // the target has, so that an existing name stops it before the target is
  // created or changed.
  if (!session.openExisting() || !extraction.scan(context.error) ||
      !session.extractor().checkSelection(context.error) || !session.create())
    return FAILED;

  session.extractor().startSecondPass();

  if (!extraction.write(context.error))
    return FAILED;

  context.output.notChecked("the contents of the entries");

  if (compressed)
    context.output.checked(compressionChecks(compression()));

  return session.finish();
}

} // unnamed namespace

CpioProbe probeCpio(const archive::Source &source, CpioKind &kind,
                    std::string &error, bool &unsupported) {
  uint8_t head[6];
  const size_t size = static_cast<size_t>(
      std::min<uint64_t>(sizeof(head), source.size()));
  size_t count = 0;

  if (size == 0)
    return CPIO_NO;

  if (!source.read(0, head, size, error))
    return CPIO_BROKEN;

  if (size == sizeof(head) && detect::isCpioMagic(head)) {
    kind = PLAIN;
    return CPIO_YES;
  }

  if (size >= 4 && memcmp(head, "pbz", 3) == 0 && head[3] != 0 &&
      strchr("xezb4", head[3]) != nullptr) {
    kind = PBZX;

    if (!pbzxHead(source, head, sizeof(head), count, error, unsupported))
      return CPIO_BROKEN;

    return count == sizeof(head) && detect::isCpioMagic(head) ? CPIO_YES
                                                              : CPIO_NO;
  }

  detect::Compression compression;

  if (size >= 2 && head[0] == 0x1f && head[1] == 0x8b) {
    kind = GZIP;
    compression = detect::COMPRESSION_GZIP;
  } else if (size >= 6 && memcmp(head, "\xfd" "7zXZ", 5) == 0) {
    kind = XZ;
    compression = detect::COMPRESSION_XZ;
  } else if (size >= 3 && memcmp(head, "BZh", 3) == 0) {
    kind = BZIP2;
    compression = detect::COMPRESSION_BZIP2;
  } else {
    return CPIO_NO;
  }

  if (!detect::decodedHead(source, compression, head, sizeof(head), count,
                           &error)) {
    error = std::string("the ") + compressionName(compression) +
            " stream cannot be decoded: " + error;
    return CPIO_BROKEN;
  }

  return count == sizeof(head) && detect::isCpioMagic(head) ? CPIO_YES
                                                            : CPIO_NO;
}

Status listCpio(Context &parent, const archive::Source &source,
                const CpioPart &part) {
  Context context(source, parent.request, parent.output);
  context.progress = parent.progress;
  Status status = OK;

  // In the new format a link without data shows the size of its data. That
  // takes a first pass; the old format has the data with every link. If the
  // first pass does not work (a damaged archive, too many links, links that
  // cannot be told apart), the sizes are those of the headers.
  uint8_t magic[6] = {0, 0, 0, 0, 0, 0};
  const size_t count = cpioHead(context, part.kind, magic, sizeof(magic));
  const std::string variant(reinterpret_cast<const char *>(magic), count);
  archive::CpioLinks links(MaxLinkGroups, MaxLinkGroups);
  ListScanner scanner(links, context.request.hash);
  bool resolved = false;

  if (variant == "070701" || variant == "070702") {
    std::string error = context.error;
    Context quiet(source, context.request, context.output);
    resolved = runPart(quiet, part, scanner) && !scanner.failed &&
               links.finish(error);
  }

  Lister lister(context, resolved ? &links : nullptr,
                resolved ? &scanner.hashes : nullptr);

  if (!runPart(context, part, lister) || lister.failed)
    status = FAILED;
  else
    context.output.notChecked("the contents of the entries");

  if (status != OK)
    parent.error = context.error;

  return status;
}

Status catCpio(Context &parent, const archive::Source &source,
               const CpioPart &part, const std::string &path) {
  Context context(source, parent.request, parent.output);
  context.progress = parent.progress;
  Catter catter(context, normalizePath(path));
  Status status = OK;

  if (!runPart(context, part, catter) || catter.failed) {
    status = FAILED;
  } else if (!catter.found) {
    context.error = "no such entry: " + path;
    status = FAILED;
  } else if (catter.secondPass()) {
    catter.startSecondPass();

    if (!runPart(context, part, catter) || catter.failed)
      status = FAILED;
  }

  if (status != OK)
    parent.error = context.error;
  else
    context.output.notChecked("the contents of the entries");

  return status;
}

struct CpioExtraction::Impl {
  Impl(Context &parent, const archive::Source &source, const CpioPart &part,
       unpack::Extractor &extractor)
      : context(source, parent.request, parent.output), part(part) {
    context.progress = parent.progress;
    // The feed reads the archive again for each pass.
    engine.reset(new unpack::CpioExtraction(
        extractor, makeFeed(context, this->part), part.prefix, part.mtime));
  }

  Context context;
  CpioPart part;
  std::unique_ptr<unpack::CpioExtraction> engine;
};

CpioExtraction::CpioExtraction(Context &parent, const archive::Source &source,
                               const CpioPart &part,
                               unpack::Extractor &extractor)
    : impl(new Impl(parent, source, part, extractor)) {}

CpioExtraction::~CpioExtraction() {}

bool CpioExtraction::scan(std::string &error) {
  return impl->engine->scan(error);
}

bool CpioExtraction::write(std::string &error) {
  return impl->engine->write(error);
}

std::unique_ptr<Handler> createCpioHandler(CpioKind kind) {
  return std::unique_ptr<Handler>(new CpioFormatHandler(kind));
}

std::unique_ptr<Handler> createXipHandler() {
  return createCpioHandler(XIP);
}

} // namespace handler
