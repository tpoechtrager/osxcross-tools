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

#include "handler/xip.h"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <map>
#include <memory>
#include <utility>
#include <vector>

#include "common/base/util/text.h"
#include "common/formats/archive/range.h"
#include "common/formats/archive/pbzx.h"
#include "common/formats/archive/xar.h"
#include "common/formats/compress/xz.h"
#include "common/formats/extract/cpio-extraction.h"
#include "handler/chunks.h"
#include "handler/extract-session.h"
#include "handler/stream.h"
#include "listing/listing.h"

namespace handler {

namespace {

// The data of a link that only stands for the first link of its file: the
// first link has the data, the others this text and zeros.
const char PlaceholderText[] = "NULLcanary";
const size_t PlaceholderSize = sizeof(PlaceholderText) - 1;
// The most files with several links that are remembered.
const size_t MaxLinkGroups = 1000000;
// The longest symbolic link target that is read.
const size_t MaxTargetSize = 65536;

std::string quote(const std::string &path) {
  return "'" + util::escape(path) + "'";
}

// The Content of the archive and its chunks.
struct XipContent {
  XipContent() : file(nullptr), offset(0), length(0) {}

  bool open(const archive::Source &source, std::string &error) {
    if (!reader.open(source, error))
      return false;

    file = reader.find("Content");

    if (file == nullptr || !file->hasData ||
        file->encoding != archive::XarFile::STORED) {
      error = "the archive has no stored member Content";
      return false;
    }

    if (!reader.dataRange(*file, offset, length, error))
      return false;

    slice.reset(new archive::SliceSource(source, offset, length));
    return archive::listPbzxChunks(*slice, chunks, error);
  }

  archive::XarReader reader;
  const archive::XarFile *file;
  uint64_t offset, length;
  std::unique_ptr<archive::SliceSource> slice;
  std::vector<archive::PbzxChunk> chunks;
};

std::string lower(std::string text) {
  for (char &c : text)
    c = static_cast<char>(tolower(static_cast<unsigned char>(c)));

  return text;
}

// A file with several links, by its first one.
struct LinkGroup {
  LinkGroup() : written(false), dataOffset(0), size(0) {}

  std::string path;
  bool written;        // the file was written, so that it can be copied
  uint64_t dataOffset; // of the data in the cpio stream
  uint64_t size;
  // The selected links that need the data of a first link that was not
  // written.
  std::vector<unpack::Entry> pending;
};

// "x": writes the entries as they come. The first link of a file has the
// data. A later link whose data is the placeholder is copied from the file
// that was written for the first one. If that was not selected, the link is
// left for writePending().
class XipWriter : public archive::CpioHandler {
public:
  explicit XipWriter(unpack::Extractor &extractor)
      : failed(false), extractor(extractor), mode(NONE), zeros(0),
        carrier(nullptr) {}

  Action entry(const archive::CpioEntry &e) override {
    current = unpack::cpioToEntry(e);
    mode = NONE;
    target.clear();
    head.clear();
    zeros = 0;
    carrier = nullptr;
    bool selected = false;

    if (!extractor.scan(current, selected, error))
      return stop();

    const bool linked = e.isRegular() && e.nlink > 1;

    if (linked) {
      const std::pair<uint64_t, uint64_t> key(e.dev, e.ino);
      const std::map<std::pair<uint64_t, uint64_t>, LinkGroup>::iterator it =
          groups.find(key);

      if (it != groups.end()) {
        carrier = &it->second;
      } else {
        if (groups.size() >= MaxLinkGroups) {
          error = "the archive has more than " +
                  std::to_string(MaxLinkGroups) +
                  " files with several links";
          return stop();
        }

        LinkGroup group;
        group.path = current.path;
        group.written = selected;
        group.dataOffset = e.dataOffset;
        group.size = e.size;
        groups[key] = group;
      }
    }

    if (!selected)
      return SKIP_DATA;

    if (e.isRegular()) {
      if (linked && e.size >= PlaceholderSize) {
        mode = PROBE;
        return READ_DATA;
      }

      if (!extractor.beginFile(current, true, std::vector<unpack::Entry>(),
                               error))
        return stop();

      mode = FILE;
      return e.size > 0 ? READ_DATA : SKIP_DATA;
    }

    if (e.isDirectory()) {
      if (!extractor.makeDirectory(current, error))
        return stop();

      return SKIP_DATA;
    }

    if (e.isSymlink()) {
      if (e.size > MaxTargetSize) {
        error = quote(e.name) + ": the symbolic link target is too long";
        return stop();
      }

      mode = LINK;
      return e.size > 0 ? READ_DATA : SKIP_DATA;
    }

    return SKIP_DATA;
  }

  bool data(const archive::CpioEntry &, const uint8_t *bytes,
            size_t size) override {
    if (mode == LINK) {
      target.append(reinterpret_cast<const char *>(bytes), size);
      return true;
    }

    if (mode == PROBE)
      return probe(bytes, size);

    return extractor.write(bytes, size, error) || (failed = true, false);
  }

  bool entryEnd(const archive::CpioEntry &) override {
    if (mode == FILE) {
      mode = NONE;
      return extractor.endFile(error) || (failed = true, false);
    }

    if (mode == PROBE) {
      mode = NONE;
      // Everything was the placeholder.
      if (carrier == nullptr) {
        error = quote(current.path) + " is a hard link without data before "
                "the link that has it";
        return (failed = true, false);
      }

      if (carrier->written)
        return extractor.copyFile(carrier->path, current, error) ||
               (failed = true, false);

      if (current.size != carrier->size) {
        error = quote(current.path) + " is a hard link to " +
                quote(carrier->path) + ", which has another size";
        return (failed = true, false);
      }

      if (!extractor.planLink(current.path, error))
        return (failed = true, false);

      carrier->pending.push_back(current);
      return true;
    }

    if (mode == LINK) {
      mode = NONE;
      current.link = target;
      return extractor.makeSymlink(current, error) || (failed = true, false);
    }

    return true;
  }

  // The files with pending links, in the order of their data.
  std::vector<const LinkGroup *> pendingGroups() const {
    std::vector<const LinkGroup *> result;

    for (const auto &item : groups) {
      if (!item.second.pending.empty())
        result.push_back(&item.second);
    }

    std::sort(result.begin(), result.end(),
              [](const LinkGroup *a, const LinkGroup *b) {
                return a->dataOffset < b->dataOffset;
              });
    return result;
  }

  bool failed;
  std::string error;

private:
  enum Mode { NONE, FILE, PROBE, LINK };

  Action stop() {
    failed = true;
    return STOP;
  }

  // A link that may be the placeholder: nothing is written until it is
  // clear that it is not. 'head' is the start of the placeholder text that
  // was seen and 'zeros' the zeros after it.
  bool probe(const uint8_t *bytes, size_t size) {
    size_t i = 0;

    while (i < size && head.size() < PlaceholderSize) {
      if (bytes[i] != static_cast<uint8_t>(PlaceholderText[head.size()]))
        return startFile(bytes + i, size - i);

      head.push_back(bytes[i++]);
    }

    size_t z = i;

    while (z < size && bytes[z] == 0)
      z++;

    zeros += z - i;
    return z == size ? true : startFile(bytes + z, size - z);
  }

  // The data is its own: writes what was held back and the rest.
  bool startFile(const uint8_t *rest, size_t size) {
    mode = FILE;

    if (!extractor.beginFile(current, true, std::vector<unpack::Entry>(),
                             error))
      return (failed = true, false);

    if (!head.empty() &&
        !extractor.write(head.data(), head.size(), error))
      return (failed = true, false);

    const std::vector<uint8_t> block(65536, 0);

    for (uint64_t left = zeros; left > 0;) {
      const size_t part =
          static_cast<size_t>(std::min<uint64_t>(left, block.size()));

      if (!extractor.write(block.data(), part, error))
        return (failed = true, false);

      left -= part;
    }

    return extractor.write(rest, size, error) || (failed = true, false);
  }

  unpack::Extractor &extractor;
  std::map<std::pair<uint64_t, uint64_t>, LinkGroup> groups;
  unpack::Entry current;
  Mode mode;
  std::string target;
  std::vector<uint8_t> head;
  uint64_t zeros;
  LinkGroup *carrier; // the group of the entry, null for its first link
};

bool checkPbzx(const std::vector<archive::PbzxChunk> &chunks,
               std::string &error, bool &unsupported) {
  for (const archive::PbzxChunk &chunk : chunks) {
    const archive::ChunkCheck result =
        archive::checkChunk(chunk, /*builtin=*/true, error);

    if (result != archive::CHUNK_OK) {
      unsupported = result == archive::CHUNK_UNSUPPORTED;
      return false;
    }
  }

  return true;
}

// Up to 'size' bytes from the start of one chunk; 'count' is how many it
// has.
bool chunkHead(const archive::Source &pbzx, const archive::PbzxChunk &chunk,
               uint8_t *head, size_t size, size_t &count,
               std::string &error) {
  count = 0;

  if (chunk.raw) {
    count = static_cast<size_t>(std::min<uint64_t>(size, chunk.size));
    return pbzx.read(chunk.offset, head, count, error);
  }

  if (chunk.kind == 'x') {
    // The start of the xz stream is enough for the first bytes.
    std::vector<uint8_t> stored(static_cast<size_t>(
        std::min<uint64_t>(chunk.storedSize, 64u << 10)));

    if (!pbzx.read(chunk.offset, stored.data(), stored.size(), error))
      return false;

    return compress::decodeXzPrefix(stored.data(), stored.size(), head, size,
                                    count, error);
  }

  // The other compressions decode the whole chunk (4 MiB in an Apple
  // Archive stream).
  if (chunk.size > (64u << 20)) {
    error = "a chunk is too large to look into";
    return false;
  }

  std::vector<uint8_t> stored(static_cast<size_t>(chunk.storedSize));
  std::vector<uint8_t> out(static_cast<size_t>(chunk.size));

  if (!pbzx.read(chunk.offset, stored.data(), stored.size(), error) ||
      !archive::decodePbzxChunk(chunk, stored.data(), out.data(), error))
    return false;

  count = std::min(size, out.size());
  memcpy(head, out.data(), count);
  return true;
}

// Writes the pending links of the groups, which are sorted by the position
// of their data. Decodes only the chunks that hold this data, each once.
bool writePending(Context &context, const archive::Source &pbzx,
                  const std::vector<archive::PbzxChunk> &chunks,
                  const std::vector<const LinkGroup *> &groups,
                  unpack::Extractor &extractor) {
  std::vector<archive::PbzxChunk> needed;
  size_t next = 0;

  // The data of the first links does not overlap, so one walk over the
  // chunks is enough.
  for (const LinkGroup *group : groups) {
    const uint64_t end = group->dataOffset + group->size;

    while (next < chunks.size() &&
           chunks[next].start + chunks[next].size <= group->dataOffset)
      ++next;

    for (size_t i = next; i < chunks.size() && chunks[i].start < end; ++i) {
      if (needed.empty() || needed.back().start < chunks[i].start)
        needed.push_back(chunks[i]);
    }
  }

  size_t chunk = 0, group = 0;
  uint64_t done = 0; // of the data of the current group
  bool open = false;

  if (!decodeInOrder(
          pbzx, needed, nullptr, context.request.jobs,
          [&](const std::vector<uint8_t> &data, std::string &error) {
            const uint64_t start = needed[chunk++].start;
            const uint64_t end = start + data.size();

            while (group < groups.size()) {
              const LinkGroup &current = *groups[group];
              const uint64_t offset = current.dataOffset + done;

              if (offset >= end)
                break;

              if (!open) {
                if (!extractor.beginFile(current.pending.front(), false,
                                         current.pending, error))
                  return false;

                open = true;
              }

              const size_t part = static_cast<size_t>(std::min<uint64_t>(
                  current.size - done, end - offset));

              if (!extractor.write(data.data() + (offset - start), part,
                                   error))
                return false;

              done += part;

              if (done < current.size)
                break;

              if (!extractor.endFile(error))
                return false;

              open = false;
              done = 0;
              ++group;
            }

            return true;
          },
          context.error))
    return false;

  if (group != groups.size()) {
    context.error = "the pbzx stream ends inside the data of a hard link";
    return false;
  }

  return true;
}

// Reads the cpio archive of the pbzx stream with the chunks of 'pbzx'.
bool feedCpio(Context &context, const archive::Source &pbzx,
              const std::vector<archive::PbzxChunk> &chunks,
              archive::CpioHandler &handler, bool &complete) {
  if (!checkPbzx(chunks, context.error, context.unsupportedCompression))
    return false;

  archive::CpioReader reader(handler);
  reader.start(0);

  if (!decodeInOrder(
          pbzx, chunks, nullptr, context.request.jobs,
          [&](const std::vector<uint8_t> &data, std::string &error) {
            if (!reader.feed(data.data(), data.size(), error))
              return false;

            // An empty error: the end that the caller wanted.
            return !reader.stopped() && !reader.finished();
          },
          context.error))
    return false;

  complete = reader.finished();

  if (!reader.finished() && !reader.stopped()) {
    context.error = "the cpio archive in the pbzx stream ends without its "
                    "trailer";
    return false;
  }

  return true;
}

} // unnamed namespace

bool runPbzxCpio(Context &context, const archive::Source &pbzx,
                 archive::CpioHandler &handler, bool &complete) {
  std::vector<archive::PbzxChunk> chunks;
  complete = false;

  return archive::listPbzxChunks(pbzx, chunks, context.error) &&
         feedCpio(context, pbzx, chunks, handler, complete);
}

bool runXipCpio(Context &context, archive::CpioHandler &handler,
                bool &complete) {
  XipContent content;
  complete = false;

  return content.open(*context.source, context.error) &&
         feedCpio(context, *content.slice, content.chunks, handler, complete);
}

bool pbzxHead(const archive::Source &pbzx, uint8_t *head, size_t size,
              size_t &count, std::string &error, bool &unsupported) {
  std::vector<archive::PbzxChunk> chunks;
  count = 0;

  if (!archive::listPbzxChunks(pbzx, chunks, error) ||
      !checkPbzx(chunks, error, unsupported))
    return false;

  // A chunk can be shorter than what the caller looks for, so the next
  // chunks follow. Every chunk has at least one byte.
  for (size_t i = 0; i < chunks.size() && count < size; ++i) {
    size_t got = 0;

    if (!chunkHead(pbzx, chunks[i], head + count, size - count, got, error))
      return false;

    count += got;
  }

  return true;
}

bool verifyXipContent(Context &context, bool complete) {
  XipContent content;
  std::string error;

  if (!context.request.verify) {
    context.output.notChecked("the SHA-1 of Content (--no-verify)");
    return true;
  }

  if (!complete) {
    context.output.notChecked("the SHA-1 of Content (the reading stopped "
                              "before the end)");
    return true;
  }

  if (!content.open(*context.source, error) ||
      lower(content.file->archivedChecksumStyle) != "sha1" ||
      content.file->archivedChecksum.size() != 40) {
    context.output.notChecked("the SHA-1 of Content (the table of contents "
                              "has none)");
    return true;
  }

  std::string digest;

  if (!archive::hashRange(*context.source, content.offset, content.length,
                          false, digest, context.error))
    return false;

  if (digest != lower(content.file->archivedChecksum)) {
    context.error = "the SHA-1 of Content does not match the table of "
                    "contents; the file is damaged (what was written "
                    "stays)";
    return false;
  }

  context.output.checked("the SHA-1 of Content");
  return true;
}

Status xipInfo(Context &context) {
  XipContent content;

  if (!content.open(*context.source, context.error))
    return FAILED;

  size_t raw = 0;
  uint64_t stored = 0, decoded = 0;

  for (const archive::PbzxChunk &chunk : content.chunks) {
    raw += chunk.raw ? 1 : 0;
    stored += chunk.storedSize;
    decoded += chunk.size;
  }

  io::Output &out = context.output;
  out.print("format: Xcode .xip (XAR archive, Content is a pbzx stream of a "
            "cpio archive)\n");
  out.print("members: %llu\n", io::number(content.reader.files().size()));
  out.print("chunks: %llu (%llu stored raw), %llu bytes stored, %llu bytes "
            "decoded\n",
            io::number(content.chunks.size()), io::number(raw),
            io::number(stored), io::number(decoded));
  out.print("checksum of Content: %s\n",
            content.file->archivedChecksum.empty()
                ? "none"
                : (content.file->archivedChecksumStyle + " " +
                   content.file->archivedChecksum)
                      .c_str());
  out.checked("the table of contents (its checksum) and the headers of the "
              "chunks");
  // --verify-signature has compared the archived bytes of Content and
  // Metadata with the table.
  if (context.request.verifySignature) {
    out.notChecked("the cpio entries (ls, cat and x read them)");
  } else {
    out.notChecked("the SHA-1 of Content and the cpio entries (ls, cat and "
                   "x read them)");
    out.notChecked("the member Metadata (it is not read)");
  }

  return OK;
}

bool streamPbzx(Context &context, const archive::Source &pbzx) {
  std::vector<archive::PbzxChunk> chunks;

  return archive::listPbzxChunks(pbzx, chunks, context.error) &&
         checkPbzx(chunks, context.error, context.unsupportedCompression) &&
         decodeInOrder(
             pbzx, chunks, nullptr, context.request.jobs,
             [&](const std::vector<uint8_t> &data, std::string &error) {
               if (context.output.write(data.data(), data.size()))
                 return true;

               error = "cannot write the output";
               return false;
             },
             context.error);
}

// The SHA-1 of the Content is not computed: cat and x check it after the
// stream, on one thread, and it is not part of the decoding.
Status xipBench(Context &context) {
  XipContent content;
  std::vector<archive::PbzxChunk> chunks;

  if (!content.open(*context.source, context.error) ||
      !archive::listPbzxChunks(*content.slice, chunks, context.error) ||
      !checkPbzx(chunks, context.error, context.unsupportedCompression))
    return FAILED;

  return benchChunks(context, *content.slice, chunks, nullptr);
}

Status xipStream(Context &context) {
  XipContent content;

  if (!content.open(*context.source, context.error) ||
      !streamPbzx(context, *content.slice))
    return FAILED;

  return verifyXipContent(context, true) ? OK : FAILED;
}

namespace {

// "x" of the cpio archive in a pbzx stream, in one pass, plus the chunks
// that pending links need.
Status extractPbzx(Context &context, const archive::Source *pbzx,
                   bool *complete) {
  ExtractSession session(context);

  if (!session.open())
    return FAILED;

  XipContent content;
  std::vector<archive::PbzxChunk> chunks;

  if (pbzx == nullptr) {
    if (!content.open(*context.source, context.error))
      return FAILED;

    pbzx = content.slice.get();
    chunks.swap(content.chunks);
  } else if (!archive::listPbzxChunks(*pbzx, chunks, context.error)) {
    return FAILED;
  }

  XipWriter writer(session.extractor());
  *complete = false;

  if (!feedCpio(context, *pbzx, chunks, writer, *complete) || writer.failed) {
    if (writer.failed)
      context.error = writer.error;

    return FAILED;
  }

  if (!writePending(context, *pbzx, chunks, writer.pendingGroups(),
                    session.extractor()))
    return FAILED;

  const Status status = session.finish();

  if (status != OK)
    return status;

  context.output.notChecked("the contents of the entries");
  return OK;
}

} // unnamed namespace

Status xipExtract(Context &context) {
  bool complete = false;
  const Status status = extractPbzx(context, nullptr, &complete);

  if (status != OK)
    return status;

  return verifyXipContent(context, complete) ? OK : FAILED;
}

Status pbzxExtract(Context &context) {
  bool complete = false;
  return extractPbzx(context, context.source, &complete);
}

} // namespace handler
