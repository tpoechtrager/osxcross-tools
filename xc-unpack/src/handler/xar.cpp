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

#include <cctype>
#include <cstdint>
#include <map>
#include <set>
#include <memory>

#include "common/base/util/bytes.h"
#include "common/crypto/crypto.h"
#include "common/formats/archive/pkg.h"
#include "common/formats/archive/range.h"
#include "common/formats/archive/xar-member.h"
#include "common/formats/archive/xar.h"
#include "handler/cpio.h"
#include "handler/extract-session.h"
#include "handler/handler.h"
#include "handler/stream.h"
#include "listing/listing.h"

namespace handler {

namespace {

const char *encodingText(const archive::XarFile &file) {
  switch (file.encoding) {
  case archive::XarFile::STORED:
    return "stored";
  case archive::XarFile::ZLIB:
    return "zlib";
  case archive::XarFile::BZIP2:
    return "bzip2";
  case archive::XarFile::XZ:
    return "xz";
  case archive::XarFile::LZMA:
    return "lzma";
  default:
    return "unknown";
  }
}

bool isHashStyle(const std::string &style) {
  return style == "sha1" || style == "sha256";
}

class HashSink : public compress::Sink {
public:
  explicit HashSink(crypto::Hasher &hasher) : hasher(hasher) {}

  bool write(const uint8_t *data, size_t size) override {
    hasher.update(data, size);
    return true;
  }

private:
  crypto::Hasher &hasher;
};

// The SHA-1 of the content of a member, decoded if it is compressed (the
// checksums of the table are not used).
bool hashMember(const archive::XarReader &reader, const archive::XarFile &file,
                std::string &digest, std::string &error) {
  std::unique_ptr<crypto::Hasher> hasher =
      crypto::getBackend().createHasher(crypto::SHA1);
  HashSink sink(*hasher);

  if (!reader.readData(file, sink, error))
    return false;

  uint8_t result[20];
  hasher->finish(result);
  digest = util::toHex(result, sizeof(result));
  return true;
}

// The members whose encoding is not known cannot be read (status 4).
bool unknownEncoding(Context &context, const archive::XarFile &data) {
  if (data.hasData && data.encoding == archive::XarFile::UNKNOWN_ENCODING) {
    context.error = "'" + data.path + "' has the encoding '" +
                    data.encodingStyle + "', which is not supported";
    return true;
  }

  return false;
}

// Reports what the checks of the members verified to the "checked:" lines.
class OutputReport : public archive::MemberReport {
public:
  explicit OutputReport(io::Output &output) : output(output) {}

  void checked(const std::string &what) override { output.checked(what); }
  void notChecked(const std::string &what) override {
    output.notChecked(what);
  }

private:
  io::Output &output;
};

// The checks of the members for a request.
class Checks {
public:
  explicit Checks(Context &context)
      : report(context.output) {
    checks.verify = context.request.verify;
    checks.report = &report;
  }

  const archive::MemberChecks &get() const { return checks; }

private:
  OutputReport report;
  archive::MemberChecks checks;
};

bool verifyStored(Context &context, const archive::XarFile &data,
                  uint64_t offset, uint64_t length) {
  return archive::checkStoredBytes(*context.source, data, offset, length,
                                   Checks(context).get(), context.error);
}

bool decodeMember(Context &context, const archive::XarReader &reader,
                  const archive::XarFile &data, compress::Sink &sink) {
  return archive::readMember(reader, data, sink, Checks(context).get(),
                             context.error);
}

// A compressed member has to be decoded to check its size and checksum.
bool checkMember(Context &context, const archive::XarReader &reader,
                 const archive::XarFile &file) {
  return archive::checkMember(reader, *context.source, file,
                              Checks(context).get(), context.error);
}

// A member Payload or Scripts of an installer package whose content is a
// cpio archive. The commands treat it as a directory of that name whose tree
// is the archive (what "pkgutil --expand-full" makes).
struct PackagePart {
  size_t index; // of the member in the table
  CpioPart cpio;
  std::unique_ptr<archive::SliceSource> slice;
  uint64_t length;
};

typedef std::vector<std::unique_ptr<PackagePart> > PackageParts;

// An installer package is either a flat component package (Bom,
// PackageInfo, Payload and Scripts at the top level) or a product archive
// (Distribution, Resources and a directory <name>.pkg for each component
// with the same members). Payload and Scripts that are stored and hold a
// cpio archive become parts; everything else stays a file, also the members of
// a product inside a product.
bool isPartName(const archive::XarFile &file) {
  return file.encoding == archive::XarFile::STORED &&
         file.path.find('/') == file.path.rfind('/') &&
         (archive::isComponentMember(file, "Payload") ||
          archive::isComponentMember(file, "LargeSegmentedPayload") ||
          archive::isComponentMember(file, "Scripts"));
}

// Finds the parts of the package. A member that cannot be read as a cpio
// archive is not a part (it stays a file); one that is cut off is an error.
bool findParts(Context &context, const archive::XarReader &reader,
               PackageParts &parts) {
  for (size_t i = 0; i < reader.files().size(); i++) {
    const archive::XarFile &file = reader.files()[i];

    if (!isPartName(file))
      continue;

    uint64_t offset = 0, length = 0;

    if (!reader.dataRange(file, offset, length, context.error))
      return false;

    std::unique_ptr<PackagePart> part(new PackagePart());
    part->index = i;
    part->length = length;
    part->slice.reset(
        new archive::SliceSource(*context.source, offset, length));
    std::string reason;

    if (length == 0)
      continue;

    const CpioProbe probe =
        probeCpio(*part->slice, part->cpio.kind, reason,
                  context.unsupportedCompression);

    if (probe == CPIO_BROKEN) {
      context.error = "'" + file.path + "': " + reason;
      return false;
    }

    if (probe == CPIO_NO)
      continue;

    part->cpio.prefix = file.path;
    part->cpio.segmented =
        archive::isComponentMember(file, "LargeSegmentedPayload");
    part->cpio.mtime = file.hasMtime ? static_cast<uint64_t>(file.mtime) : 0;
    parts.push_back(std::move(part));
  }

  return true;
}

const char *kindText(CpioKind kind) {
  switch (kind) {
  case PBZX:
    return "pbzx";
  case GZIP:
    return "gzip";
  case XZ:
    return "xz";
  case BZIP2:
    return "bzip2";
  default:
    return "plain";
  }
}

class XarHandler : public Handler {
public:
  explicit XarHandler(bool package) : package(package) {}

  detect::Format format() const override {
    return package ? detect::PKG : detect::XAR;
  }

  Status info(Context &context) override;
  Status list(Context &context) override;
  Status cat(Context &context) override;
  Status extract(Context &context) override;

private:
  static bool open(Context &context, archive::XarReader &reader);
  bool openParts(Context &context, const archive::XarReader &reader,
                 PackageParts &parts) const;

  bool package;
};

bool XarHandler::openParts(Context &context, const archive::XarReader &reader,
                           PackageParts &parts) const {
  return !package || findParts(context, reader, parts);
}

bool XarHandler::open(Context &context, archive::XarReader &reader) {
  return reader.open(*context.source, context.error);
}

Status XarHandler::info(Context &context) {
  archive::XarReader reader;

  if (!open(context, reader))
    return FAILED;

  size_t counts[5] = {0, 0, 0, 0, 0};
  std::map<std::string, size_t> encodings;
  uint64_t archived = 0, extracted = 0;

  for (const archive::XarFile &file : reader.files()) {
    if (file.type == "directory")
      counts[1]++;
    else if (file.type == "symlink")
      counts[2]++;
    else if (file.type == "hardlink" && file.typeLink != "original")
      counts[3]++;
    else if (file.type == "file" || file.type == "hardlink")
      counts[0]++;
    else
      counts[4]++;

    if (file.hasData) {
      encodings[encodingText(file)]++;
      archived += file.length;
      extracted += file.size;
    }
  }

  PackageParts parts;

  if (!openParts(context, reader, parts))
    return FAILED;

  io::Output &out = context.output;
  out.print("format: %s\n", package ? "installer package (XAR archive)"
                                    : "XAR archive");
  out.print("entries: %llu (%llu files, %llu directories, %llu symbolic "
            "links, %llu hard links, %llu other)\n",
            io::number(reader.files().size()), io::number(counts[0]),
            io::number(counts[1]), io::number(counts[2]),
            io::number(counts[3]), io::number(counts[4]));
  out.print("table of contents: %llu bytes stored, %llu bytes decoded\n",
            static_cast<unsigned long long>(reader.tocStoredSize()),
            static_cast<unsigned long long>(reader.tocDecodedSize()));
  out.print("table checksum: %s (header algorithm %u)\n",
            reader.tocChecksumStyle().empty()
                ? "none"
                : reader.tocChecksumStyle().c_str(),
            reader.headerChecksumAlgorithm());
  out.print("encodings:");

  for (const std::pair<const std::string, size_t> &item : encodings)
    out.print(" %s=%llu", item.first.c_str(), io::number(item.second));

  out.print("%s\n", encodings.empty() ? " none" : "");
  out.print("data: %llu bytes stored in the archive, %llu bytes decoded\n",
            static_cast<unsigned long long>(archived),
            static_cast<unsigned long long>(extracted));

  if (package) {
    out.print("parts that are cpio archives:");

    for (const std::unique_ptr<PackagePart> &part : parts)
      out.print(" %s (%s, %llu bytes)", part->cpio.prefix.c_str(),
                kindText(part->cpio.kind), io::number(part->length));

    out.print("%s\n", parts.empty() ? " none" : "");
  }

  if (reader.signatureStyles().empty()) {
    out.print("signature: none\n");
  } else {
    out.print("signature: present, %s (",
              context.request.verifySignature ? "see below"
                                              : "not verified");

    for (size_t i = 0; i < reader.signatureStyles().size(); i++)
      out.print("%s%s", i ? ", " : "", reader.signatureStyles()[i].c_str());

    out.print(")\n");
  }

  if (isHashStyle(reader.tocChecksumStyle()))
    out.checked("checksum of the table of contents (" +
                reader.tocChecksumStyle() + ")");
  else
    out.notChecked("checksum of the table of contents (style '" +
                   reader.tocChecksumStyle() + "' is not read)");

  // --verify-signature has checked the archived data of the members and
  // reported the signature.
  if (!context.request.verifySignature)
    out.notChecked("checksums of the members (checked by cat)");

  if (package)
    out.notChecked("the cpio archives (ls, cat and x read them)");

  if (!context.request.verifySignature)
    out.notChecked("signature");

  return OK;
}

Status XarHandler::list(Context &context) {
  archive::XarReader reader;

  if (!open(context, reader))
    return FAILED;

  std::map<std::string, std::string> byId;
  PackageParts parts;

  if (!openParts(context, reader, parts))
    return FAILED;

  for (const archive::XarFile &file : reader.files())
    byId[file.id] = file.path;

  bool failed = false;
  size_t nextPart = 0;

  for (size_t index = 0; index < reader.files().size(); index++) {
    const archive::XarFile &file = reader.files()[index];

    // The member is a directory with the tree of its cpio archive.
    if (nextPart < parts.size() && parts[nextPart]->index == index) {
      const PackagePart &part = *parts[nextPart++];

      if (listCpio(context, *part.slice, part.cpio) != OK)
        return FAILED;

      continue;
    }

    listing::Entry entry;
    entry.path = file.path;
    entry.hasMode = file.hasMode;
    entry.mode = file.mode;
    entry.hasUid = file.hasUid;
    entry.uid = file.uid;
    entry.hasGid = file.hasGid;
    entry.gid = file.gid;
    entry.hasMtime = file.hasMtime;
    entry.mtime = file.mtime;
    entry.size = file.size;

    if (file.type == "directory") {
      entry.type = listing::Entry::DIRECTORY;
    } else if (file.type == "symlink") {
      entry.type = listing::Entry::SYMLINK;
      entry.link = file.linkTarget;
    } else if (file.type == "hardlink" && !file.typeLink.empty() &&
               file.typeLink != "original") {
      entry.type = listing::Entry::HARDLINK;
      entry.link = byId.count(file.typeLink) ? byId[file.typeLink] : "";
    } else if (file.type == "file" || file.type == "hardlink") {
      entry.type = listing::Entry::FILE;
    } else {
      entry.type = listing::Entry::OTHER;
    }

    entry.hasSize = entry.type == listing::Entry::FILE;

    if (context.request.hash && entry.type == listing::Entry::FILE) {
      if (!file.hasData) {
        entry.hash = "da39a3ee5e6b4b0d3255bfef95601890afd80709";
      } else {
        std::string error;

        if (!hashMember(reader, file, entry.hash, error)) {
          entry.hash = "ERROR " + error;
          failed = true;
        }
      }
    }

    if (!listing::writeEntry(context.output, entry, context.request.raw,
                             context.request.hash)) {
      context.error = "cannot write the output";
      return FAILED;
    }
  }

  context.output.checked("checksum of the table of contents");
  context.output.notChecked("checksums of the members");
  return failed ? PARTIAL : OK;
}

Status XarHandler::cat(Context &context) {
  if (!context.request.hasPath) {
    context.error = "xar archives need a path (see 'ls')";
    return FAILED;
  }

  archive::XarReader reader;

  if (!open(context, reader))
    return FAILED;

  const std::string wanted = normalizePath(context.request.path);
  const archive::XarFile *file = nullptr;
  PackageParts parts;

  if (!openParts(context, reader, parts))
    return FAILED;

  // A path in the tree of a cpio archive.
  for (const std::unique_ptr<PackagePart> &part : parts) {
    const std::string &prefix = part->cpio.prefix;

    if (wanted == prefix ||
        (wanted.size() > prefix.size() &&
         wanted.compare(0, prefix.size(), prefix) == 0 &&
         wanted[prefix.size()] == '/')) {
      if (!checkMember(context, reader, reader.files()[part->index]))
        return FAILED;

      return catCpio(context, *part->slice, part->cpio, wanted);
    }
  }

  for (const archive::XarFile &candidate : reader.files()) {
    if (normalizePath(candidate.path) == wanted) {
      file = &candidate;
      break;
    }
  }

  if (file == nullptr) {
    context.error = "no such entry: " + context.request.path;
    return FAILED;
  }

  if (file->type == "directory") {
    context.error = "'" + file->path + "' is a directory";
    return FAILED;
  }

  if (file->type == "symlink") {
    const std::string text = file->linkTarget + "\n";

    if (!context.output.write(reinterpret_cast<const uint8_t *>(text.data()),
                              text.size())) {
      context.error = "cannot write the output";
      return FAILED;
    }

    return OK;
  }

  const archive::XarFile *data = archive::findLinkData(reader, *file);

  if (data == nullptr) {
    context.error = "the hard link '" + file->path +
                    "' refers to an entry that does not exist";
    return FAILED;
  }

  if (file->type != "file" && file->type != "hardlink") {
    context.error = "'" + file->path + "' is not a regular file";
    return FAILED;
  }

  if (!data->hasData)
    return OK;

  if (unknownEncoding(context, *data))
    return UNSUPPORTED;

  uint64_t offset = 0, length = 0;

  if (!reader.dataRange(*data, offset, length, context.error))
    return FAILED;

  // The checksum of the stored bytes is checked before anything is written,
  // so that damaged data does not reach the output. The checksum of the
  // decoded content of a compressed member can only be checked after it.
  if (!verifyStored(context, *data, offset, length))
    return FAILED;

  return decodeMember(context, reader, *data, context.output.out) ? OK
                                                                    : FAILED;
}

Status XarHandler::extract(Context &context) {
  archive::XarReader reader;

  if (!open(context, reader))
    return FAILED;

  ExtractSession session(context);
  unpack::Extractor &extractor = session.extractor();
  const std::vector<archive::XarFile> &files = reader.files();
  std::vector<unpack::Entry> entries(files.size());
  std::vector<char> selected(files.size(), 0);
  std::vector<const archive::XarFile *> data(files.size(), nullptr);
  PackageParts parts;
  std::vector<size_t> partOf(files.size(), SIZE_MAX);
  // The entries whose data a selected hard link has, and the first file that
  // was written for each.
  std::set<const archive::XarFile *> referenced;
  std::map<const archive::XarFile *, unpack::Entry> written;
  // Package preflight: the data that was counted, and whether later paths can
  // be hard links to the first file of it.
  std::map<const archive::XarFile *, bool> counted;

  if (!openParts(context, reader, parts) || !session.openExisting())
    return FAILED;

  for (size_t k = 0; k < parts.size(); k++)
    partOf[parts[k]->index] = k;

  std::vector<std::unique_ptr<CpioExtraction> > extractions;

  // Every entry is checked before anything is written: names, types, what
  // the hard links refer to, and the encoding of the data. A part is a
  // directory with the tree of its cpio archive, which a first pass over the
  // archive checks as well.
  for (size_t i = 0; i < files.size(); i++) {
    if (partOf[i] != SIZE_MAX) {
      const PackagePart &part = *parts[partOf[i]];
      if (!checkMember(context, reader, files[i]))
        return FAILED;

      extractions.push_back(std::unique_ptr<CpioExtraction>(new CpioExtraction(
          context, *part.slice, part.cpio, extractor)));

      if (!extractions.back()->scan(context.error))
        return FAILED;

      continue;
    }

    const archive::XarFile &file = files[i];
    unpack::Entry &x = entries[i];
    x.path = file.path;
    x.hasMode = file.hasMode;
    x.mode = file.mode;
    x.hasMtime = file.hasMtime;
    x.mtime = file.mtime;
    bool isFile = false;

    if (file.type == "directory") {
      x.type = unpack::Entry::DIRECTORY;
    } else if (file.type == "symlink") {
      x.type = unpack::Entry::SYMLINK;
      x.link = file.linkTarget;
    } else if (file.type == "file" || file.type == "hardlink") {
      x.type = unpack::Entry::FILE;
      isFile = true;
    } else {
      x.type = unpack::Entry::OTHER;
      x.kind = "an entry of the type '" + file.type + "'";
    }

    bool isSelected = false;

    if (!extractor.scan(x, isSelected, context.error))
      return FAILED;

    selected[i] = isSelected;

    if (isSelected && !extractor.checkDestination(x, context.error))
      return FAILED;

    if (package && isSelected &&
        (!extractor.planPath(x, context.error) ||
         (x.type == unpack::Entry::SYMLINK &&
          !extractor.planTarget(x, context.error))))
      return FAILED;

    if (!isSelected || !isFile)
      continue;

    const archive::XarFile *holder =
        archive::findStrictLinkData(reader, file, context.error);

    if (holder == nullptr)
      return FAILED;

    data[i] = holder;
    x.size = holder->hasData ? holder->size : 0;

    if (unknownEncoding(context, *holder))
      return UNSUPPORTED;

    if (holder != &file)
      referenced.insert(holder);

    if (package) {
      const bool linked = counted.count(holder) != 0 && counted[holder];

      if (!linked && !extractor.planBytes(x, 1, context.error))
        return FAILED;

      counted.insert(std::make_pair(holder, extractor.canLink(x)));

      if (holder->hasData && !checkMember(context, reader, *holder))
        return FAILED;
    }

    if (holder->hasData && holder->encoding == archive::XarFile::STORED &&
        holder->length != holder->size) {
      context.error = "the stored length of '" + holder->path +
                      "' differs from its size";
      return FAILED;
    }
  }

  if (!extractor.checkSelection(context.error) || !session.create())
    return FAILED;

  if (package)
    extractor.startSecondPass();

  size_t nextExtraction = 0;

  for (size_t i = 0; i < files.size(); i++) {
    if (partOf[i] != SIZE_MAX) {
      if (!extractions[nextExtraction++]->write(context.error))
        return FAILED;

      continue;
    }

    if (!selected[i])
      continue;

    const unpack::Entry &x = entries[i];

    if (x.type == unpack::Entry::DIRECTORY) {
      if (!extractor.makeDirectory(x, context.error))
        return FAILED;
    } else if (x.type == unpack::Entry::SYMLINK) {
      if (!extractor.makeSymlink(x, context.error))
        return FAILED;
    } else {
      uint64_t offset = 0, length = 0;
      const bool shared = referenced.count(data[i]) != 0;

      if (shared) {
        const auto first = written.find(data[i]);

        if (first != written.end() &&
            extractor.canLink(first->second)) {
          if (!extractor.makeHardLink(first->second.path, x, context.error))
            return FAILED;

          continue;
        }

        written.insert(std::make_pair(data[i], x));
      }

      if (data[i]->hasData &&
          (!reader.dataRange(*data[i], offset, length, context.error) ||
           !verifyStored(context, *data[i], offset, length)))
        return FAILED;

      if (!extractor.beginFile(x, true, std::vector<unpack::Entry>(),
                               context.error))
        return FAILED;

      ExtractSink sink(extractor);

      if (data[i]->hasData &&
          !decodeMember(context, reader, *data[i], sink)) {
        if (!sink.error.empty())
          context.error = sink.error;

        return FAILED;
      }

      if (!extractor.endFile(context.error))
        return FAILED;
    }
  }

  return session.finish();
}

} // unnamed namespace

std::unique_ptr<Handler> createXarHandler(bool package) {
  return std::unique_ptr<Handler>(new XarHandler(package));
}

} // namespace handler
