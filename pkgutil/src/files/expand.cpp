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
 *  exception for OpenSSL; see pkgutil/COPYING.                        *
 ***********************************************************************/

#include "files/expand.h"

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <map>
#include <memory>

#include "common/base/platform/attributes.h"
#include "common/base/platform/directory.h"
#include "common/base/platform/platform.h"
#include "common/base/util/text.h"
#include "common/formats/archive/cpio.h"
#include "common/formats/archive/file-source.h"
#include "common/formats/archive/pkg.h"
#include "common/formats/archive/xar-member.h"
#include "common/formats/archive/xar.h"
#include "common/formats/extract/cpio-extraction.h"
#include "common/formats/extract/extractor.h"
#include "common/formats/extract/names.h"
#include "common/formats/extract/segments.h"
#include "common/formats/package/package-info.h"
#include "files/attributes.h"

namespace files {

namespace {

class ExtractSink : public compress::Sink {
public:
  explicit ExtractSink(unpack::Extractor &extractor) : extractor(extractor) {}

  bool write(const uint8_t *data, size_t size) override {
    return extractor.write(data, size, error);
  }

  std::string error;

private:
  unpack::Extractor &extractor;
};

// The members of the lists are in the order of the table, so their addresses
// increase.
bool isPart(const archive::XarFile &file, bool full,
            const std::vector<const archive::XarFile *> &scripts,
            const std::vector<const archive::XarFile *> &payloads) {
  return std::binary_search(scripts.begin(), scripts.end(), &file) ||
         (full &&
          std::binary_search(payloads.begin(), payloads.end(), &file));
}

typedef std::map<std::string, const archive::XarFile *> Members;

// Whether 'payload' is a LargeSegmentedPayload that the PackageInfo beside it
// declares as segmented.
bool isSegmented(const archive::XarReader &reader,
                 const archive::XarFile &payload, const Members &infos) {
  const std::string name = "LargeSegmentedPayload";

  if (!archive::isComponentMember(payload, name))
    return false;

  const Members::const_iterator found = infos.find(
      payload.path.substr(0, payload.path.size() - name.size()) +
      "PackageInfo");

  if (found == infos.end() ||
      found->second->size > package::MaxPackageInfoSize)
    return false;

  compress::MemorySink document;
  package::PackageInfo info;
  std::string error;
  return archive::readMember(reader, *found->second, document,
                             archive::MemberChecks(), error) &&
         package::readPackageInfo(document.bytes, info, error) &&
         info.largeSegmented;
}

// Reads through a cpio archive and keeps nothing.
class SkipEntries : public archive::CpioHandler {
public:
  Action entry(const archive::CpioEntry &) override { return SKIP_DATA; }
};

// Whether 'member' is a chunked stream of another kind than pbzx that cannot
// be decoded, such as pbze in a build without LZFSE.
bool isUnreadableStream(const archive::XarReader &reader,
                        const archive::XarFile &member) {
  uint8_t magic[4];
  std::string error;

  if (member.length < sizeof(magic) ||
      !reader.getSource().read(reader.heapOffset() + member.offset, magic,
                               sizeof(magic), error) ||
      std::memcmp(magic, "pbz", 3) != 0 || magic[3] == 'x')
    return false;

  SkipEntries entries;
  return !archive::readPayload(reader, member, entries, error);
}

bool isSameFile(const archive::XarFile &a, const archive::XarFile &b) {
  return b.type == a.type && b.hasMode == a.hasMode && b.mode == a.mode &&
         b.hasData && a.hasData && b.size == a.size &&
         !a.extractedChecksum.empty() &&
         b.extractedChecksumStyle == a.extractedChecksumStyle &&
         b.extractedChecksum == a.extractedChecksum;
}

// The number that Apple's pkgutil gives the kind of a payload, or 0 for one
// that it cannot unpack (xz, pbzz, pbz4).
uint8_t getPayloadEncoding(const archive::XarReader &reader,
                           const archive::XarFile &payload) {
  const archive::SliceSource slice(
      reader.getSource(), reader.heapOffset() + payload.offset, payload.length);

  switch (archive::probePayload(slice)) {
  case archive::PAYLOAD_CPIO:
    return 1;
  case archive::PAYLOAD_GZIP:
    return 2;
  case archive::PAYLOAD_BZIP2:
    return 3;
  case archive::PAYLOAD_PBZX:
    break;
  case archive::PAYLOAD_XZ:
  case archive::PAYLOAD_UNKNOWN:
    return 0;
  }

  uint8_t magic[4];
  std::string error;

  if (!slice.read(0, magic, sizeof(magic), error))
    return 0;

  return magic[3] == 'x' ? 4 : magic[3] == 'b' ? 5 : magic[3] == 'e' ? 6 : 0;
}

// Sets the attribute that Apple's --expand-full leaves on the directory of a
// component. A file system without attributes is no reason for a warning.
void setPayloadEncoding(const archive::XarReader &reader,
                        const archive::XarFile &payload,
                        const std::string &target) {
  const size_t slash = payload.path.rfind('/');
  const std::string name = payload.path.substr(slash + 1);
  const uint8_t encoding = getPayloadEncoding(reader, payload);

  if (name != "Payload" || !encoding)
    return;

  // 32 bits, little-endian.
  platform::writeEntryAttribute(
      slash == std::string::npos ? target
                                 : target + "/" + payload.path.substr(0, slash),
      "com.apple.PackageKit.PayloadEncoding", {encoding, 0, 0, 0});
}

} // unnamed namespace

int expandPackage(const std::string &path, const std::string &directory,
                  bool full, std::ostream &, std::ostream &err,
                  uint64_t segmentSize) {
  const std::string failure =
      "Could not open package for expansion: " + path;
  archive::FileSource source;
  archive::XarReader reader;
  std::string error;
  platform::FileInfo info;
  const std::string file = platform::normalizePath(path);

  if (!platform::getFileInfo(file, true, info) ||
      info.type != platform::FILE_REGULAR || !source.open(file, error) ||
      !reader.open(source, error)) {
    err << failure << "\n";
    return 1;
  }

  const std::string target = platform::normalizePath(directory);

  if (platform::getFileInfo(target, false, info)) {
    if (full)
      err << "Could not unarchive " << path << " (The operation couldn\xe2\x80"
          << "\x99t be completed. File exists)\n";
    else
      err << "Error encountered while creating " << directory
          << ". Error 17: File exists\n";

    return 1;
  }

  // The first pass checks the whole package before the directory is made;
  // the extractor takes the directory when it is open.
  platform::Directory root;
  unpack::Extractor extractor(root, unpack::Limits(),
                              std::vector<std::string>());
  // Apple's pkgutil sets the modes of the package whatever the umask is.
  extractor.setExactModes(true);
  const std::vector<const archive::XarFile *> scripts =
      archive::findComponentMembers(reader, "Scripts");
  const std::vector<const archive::XarFile *> payloads =
      archive::findPayloads(reader);
  Members packageInfos;

  for (const archive::XarFile *info :
       archive::findComponentMembers(reader, "PackageInfo"))
    packageInfos.insert(std::make_pair(info->path, info));

  archive::MemberChecks checks;
  const std::vector<archive::XarFile> &files = reader.files();
  std::vector<unpack::Entry> entries(files.size());
  std::vector<const archive::XarFile *> data(files.size(), nullptr);
  std::vector<std::unique_ptr<unpack::CpioExtraction> > extractions;
  std::vector<char> isPartMember(files.size(), 0);
  // Files that the table names a second time.
  std::vector<char> isRepeated(files.size(), 0);
  std::map<std::string, const archive::XarFile *> seenFiles;

  for (size_t i = 0; i < files.size(); ++i) {
    const archive::XarFile &member = files[i];

    if (member.type == "file") {
      const auto seen = seenFiles.insert(std::make_pair(member.path, &member));

      // The installer of Go 1.17 has one of its resources twice, and Apple's
      // pkgutil expands it. Two entries that differ stay an error.
      if (!seen.second && isSameFile(*seen.first->second, member)) {
        isRepeated[i] = 1;
        continue;
      }
    }

    const bool part =
        member.hasData && isPart(member, full, scripts, payloads);
    const bool unpackable =
        part && member.encoding == archive::XarFile::STORED &&
        archive::probePayload(archive::SliceSource(
            source, reader.heapOffset() + member.offset, member.length)) !=
            archive::PAYLOAD_UNKNOWN &&
        // --expand keeps such Scripts as a file.
        (full || !isUnreadableStream(reader, member));

    // --expand-full must not leave a payload packed; an empty one has nothing
    // to unpack.
    if (part && full && !unpackable && member.length > 0) {
      err << "pkgutil: cannot unpack '" << util::escape(member.path) << "': "
          << (member.encoding == archive::XarFile::STORED
                  ? "not a cpio archive"
                  : "compressed by the archive")
          << "\n";
      return 1;
    }

    if (unpackable) {
      if (!archive::checkMember(reader, source, member, checks, error)) {
        err << "pkgutil: " << error << "\n";
        return 1;
      }

      isPartMember[i] = 1;
      const archive::XarFile *packed = &member;
      unpack::CpioFeed feed = [&reader, packed](archive::CpioHandler &handler,
                                                std::string &reason) {
        return archive::readPayload(reader, *packed, handler, reason);
      };

      if (isSegmented(reader, member, packageInfos))
        feed = unpack::joinSegments(feed, segmentSize);

      extractions.push_back(std::unique_ptr<unpack::CpioExtraction>(
          new unpack::CpioExtraction(
              extractor, feed, member.path,
              member.hasMtime ? static_cast<uint64_t>(member.mtime) : 0)));

      if (!extractions.back()->scan(error)) {
        err << "pkgutil: " << error << "\n";
        return 1;
      }

      continue;
    }

    unpack::Entry &entry = entries[i];
    entry.path = member.path;
    // Without a stored mode, Apple's pkgutil creates a new file.
    entry.hasMode = true;
    entry.mode = member.hasMode ? member.mode : 0666 & ~platform::getUmask();
    entry.hasMtime = member.hasMtime;
    entry.mtime = member.mtime;
    bool isFile = false;

    if (member.type == "directory") {
      entry.type = unpack::Entry::DIRECTORY;
      if (!member.hasMode)
        entry.mode = 0777 & ~platform::getUmask();

      // Measured with Apple's pkgutil: --expand keeps the stored mode,
      // such as 0700 for the component directories of a product archive.
      // --expand-full makes them as a new directory.
      if (full) {
        entry.hasMode = true;
        entry.mode = (0777 & ~platform::getUmask()) | 0700;
      }
    } else if (member.type == "symlink") {
      entry.type = unpack::Entry::SYMLINK;
      entry.link = member.linkTarget;
    } else if (member.type == "file" || member.type == "hardlink") {
      entry.type = unpack::Entry::FILE;
      isFile = true;
    } else {
      entry.type = unpack::Entry::OTHER;
      entry.kind = "an entry of the type '" + member.type + "'";
    }

    bool selected = false;

    if (!extractor.scan(entry, selected, error) ||
        !extractor.checkDestination(entry, error) ||
        !extractor.planPath(entry, error) ||
        (entry.type == unpack::Entry::SYMLINK &&
         !extractor.planTarget(entry, error))) {
      err << "pkgutil: " << error << "\n";
      return 1;
    }

    if (!isFile)
      continue;

    const archive::XarFile *holder =
        archive::findStrictLinkData(reader, member, error);

    if (holder == nullptr) {
      err << "pkgutil: " << error << "\n";
      return 1;
    }

    data[i] = holder;
    entry.size = holder->hasData ? holder->size : 0;

    if (!extractor.planBytes(entry, 1, error) ||
        (holder->hasData &&
         !archive::checkMember(reader, source, *holder, checks, error))) {
      err << "pkgutil: " << error << "\n";
      return 1;
    }
  }

  if (!checkAttributes(reader, error)) {
    err << "pkgutil: " << error << "\n";
    return 1;
  }

  if (!extractor.checkSelection(error)) {
    err << "pkgutil: " << error << "\n";
    return 1;
  }

  // The destination itself gets the mode of a new directory; Apple's tool
  // gives --expand 0755 at most. The owner must be able to use it, which
  // Apple's tool does not ensure.
  const unsigned targetMode = full ? 0777 : 0755;
  const unsigned mask = platform::getUmask();

  if (!platform::makeDirectory(target, targetMode) ||
      ((mask & 0700) != 0 &&
       !platform::setMode(target, (targetMode & ~mask) | 0700)) ||
      !root.openRoot(target) || !extractor.rootReady(error)) {
    err << "Error encountered while creating " << directory << ". Error "
        << errno << ": " << platform::getErrorMessage(errno) << "\n";
    return 1;
  }

  extractor.startSecondPass();
  size_t nextExtraction = 0;

  for (size_t i = 0; i < files.size(); ++i) {
    bool ok = true;

    if (isRepeated[i])
      continue;

    if (isPartMember[i]) {
      ok = extractions[nextExtraction++]->write(error);
    } else {
      const unpack::Entry &entry = entries[i];

      if (entry.type == unpack::Entry::DIRECTORY) {
        ok = extractor.makeDirectory(entry, error);
      } else if (entry.type == unpack::Entry::SYMLINK) {
        ok = extractor.makeSymlink(entry, error);
      } else {
        ok = extractor.beginFile(entry, true, std::vector<unpack::Entry>(),
                                 error);

        if (ok && data[i]->hasData) {
          ExtractSink sink(extractor);
          ok = archive::readMember(reader, *data[i], sink, checks, error);

          if (!ok && !sink.error.empty())
            error = sink.error;
        }

        ok = ok && extractor.endFile(error);
      }
    }

    if (!ok) {
      err << "pkgutil: " << error << "\n";
      return 1;
    }
  }

  if (!extractor.finish(error)) {
    err << "pkgutil: " << error << "\n";
    return 1;
  }

  for (size_t i = 0; full && i < files.size(); ++i) {
    if (isPartMember[i])
      setPayloadEncoding(reader, files[i], target);
  }

  AttributeFailures failures;
  restoreAttributes(reader, target, failures);

  // Apple's --expand leaves the ._ files of a Scripts archive as they are.
  for (size_t i = 0; full && i < files.size(); ++i) {
    if (isPartMember[i])
      mergeAppleDouble(target + "/" + files[i].path, failures);
  }

  failures.warn("not all extended attributes could be restored", err);

  return 0;
}

} // namespace files
