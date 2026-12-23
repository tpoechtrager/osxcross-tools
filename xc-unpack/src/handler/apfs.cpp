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

#include "handler/apfs.h"

#include <algorithm>
#include <cstring>
#include <memory>
#include <string>

#include "common/base/util/text.h"
#include "common/formats/archive/range.h"
#include "common/formats/image/apfs/container.h"
#include "common/formats/image/apfs/volume.h"
#include "handler/chunks.h"
#include "handler/extract-session.h"
#include "handler/volume-visitors.h"

namespace handler {

namespace {

namespace apfs = image::apfs;

unsigned long long big(uint64_t value) {
  return static_cast<unsigned long long>(value);
}

bool holdsApfs(const archive::Source &disk, const image::Partition &p) {
  // The magic number of a container can be damaged or unreadable. These are
  // the types in a GUID partition table and in an Apple partition map.
  if (p.type == "7c3457ef-0000-11aa-aa11-00306543ecac" ||
      p.type == "Apple_APFS")
    return true;

  uint8_t magic[4];
  std::string error;

  return p.size >= 36 &&
         disk.read(p.offset + 32, magic, sizeof(magic), error) &&
         memcmp(magic, "NXSB", sizeof(magic)) == 0;
}

// A partition with a container, opened or not.
struct Found {
  size_t partition;
  std::unique_ptr<archive::SliceSource> slice;
  std::unique_ptr<apfs::Container> container;
  apfs::Result result;
  std::string error;
};

// One volume of the list that the numbers of --volume refer to.
struct Candidate {
  size_t found;
  const apfs::VolumeInfo *info;
};

// Whether 'p' shares bytes with a partition of 'found'.
bool overlapsFound(const std::vector<image::Partition> &partitions,
                   const std::vector<Found> &found, const image::Partition &p) {
  for (const Found &f : found) {
    const image::Partition &other = partitions[f.partition];

    if (p.offset < other.offset + other.size &&
        other.offset < p.offset + p.size)
      return true;
  }

  return false;
}

std::vector<Found> openContainers(
    const archive::Source &disk,
    const std::vector<image::Partition> &partitions) {
  std::vector<Found> found;

  for (size_t i = 0; i < partitions.size(); i++) {
    const image::Partition &p = partitions[i];

    if (!holdsApfs(disk, p))
      continue;

    Found f;
    f.partition = i;
    f.slice.reset(new archive::SliceSource(disk, p.offset, p.size));
    f.container.reset(new apfs::Container);

    // A table can name the blocks of one container thousands of times.
    if (overlapsFound(partitions, found, p)) {
      f.result = apfs::DAMAGED;
      f.error = "the partition overlaps another one";
    } else {
      f.result = f.container->open(*f.slice, f.error);
    }

    // The magic number or the type is there, so the superblock is damaged.
    if (f.result == apfs::NOT_APFS) {
      f.result = apfs::DAMAGED;
      f.error = "the container superblock in block 0 is damaged";
    }

    found.push_back(std::move(f));
  }

  return found;
}

std::vector<Candidate> listVolumes(const std::vector<Found> &found) {
  std::vector<Candidate> volumes;

  for (size_t i = 0; i < found.size(); i++) {
    if (found[i].result != apfs::OPENED)
      continue;

    for (const apfs::VolumeInfo &info : found[i].container->volumes())
      volumes.push_back(Candidate{i, &info});
  }

  return volumes;
}

std::string quoted(const std::string &name) {
  return "'" + util::escape(name) + "'";
}

// "0 'First', 1 'Second' (the volume is encrypted)".
std::string listText(const std::vector<Candidate> &volumes) {
  std::string text;

  for (size_t i = 0; i < volumes.size(); i++) {
    const apfs::VolumeInfo &info = *volumes[i].info;
    text += (i == 0 ? "" : ", ") + std::to_string(i) + " " + quoted(info.name);

    if (!info.unsupported.empty())
      text += " (" + info.unsupported + ")";
  }

  return text;
}

Status statusOf(apfs::Result result) {
  return result == apfs::UNSUPPORTED ? UNSUPPORTED : FAILED;
}

// The volume that the command reads.
Status choose(Context &context, const std::vector<Found> &found,
              const std::vector<Candidate> &volumes, size_t &index) {
  const Request &request = context.request;

  if (volumes.empty()) {
    for (const Found &f : found) {
      if (f.result != apfs::OPENED) {
        context.error = f.error;
        return statusOf(f.result);
      }
    }

    context.error = "the APFS container has no volume";
    return UNSUPPORTED;
  }

  std::vector<size_t> matches;

  if (request.hasVolume) {
    for (size_t i = 0; i < volumes.size(); i++) {
      if (volumes[i].info->name == request.volume)
        matches.push_back(i);
    }

    if (matches.size() > 1) {
      context.error = "several volumes have the name " +
                      quoted(request.volume) + "; choose by number: " +
                      listText(volumes);
      return UNSUPPORTED;
    }

    for (size_t i = 0; matches.empty() && i < volumes.size(); i++) {
      if (std::to_string(i) == request.volume)
        matches.push_back(i);
    }

    if (matches.empty()) {
      context.error = "no such volume " + quoted(request.volume) + "; " +
                      listText(volumes);
      return FAILED;
    }
  } else {
    for (size_t i = 0; i < volumes.size(); i++) {
      if (volumes[i].info->unsupported.empty())
        matches.push_back(i);
    }

    if (matches.size() > 1) {
      context.error =
          "several volumes; choose one with --volume: " + listText(volumes);
      return UNSUPPORTED;
    }

    // None can be read; the reason of the first one is given.
    if (matches.empty())
      matches.push_back(0);
  }

  index = matches[0];
  const apfs::VolumeInfo &info = *volumes[index].info;

  if (!info.unsupported.empty()) {
    context.error = "volume " + quoted(info.name) + ": " + info.unsupported;

    if (volumes.size() > 1 && !request.hasVolume)
      context.error += "; " + listText(volumes);

    return UNSUPPORTED;
  }

  return OK;
}

// "ls -s" of a volume. Holes and blocks that are used many times let a small
// image have files of any size, which would take years to read. The files that
// go beyond a limit far above the size of the container are listed with an
// error instead of their hash.
class HashLister : public image::VolumeVisitor {
public:
  HashLister(Context &context, const image::Volume &volume,
             uint64_t containerBytes)
      : lister(context, volume),
        left(DefaultMaxSize + std::min<uint64_t>(containerBytes,
                                                 UINT64_MAX / 128) * 64) {}

  Action entry(const image::VolumeEntry &e) override {
    if (e.type != image::VolumeEntry::FILE || !e.unreadable.empty())
      return lister.entry(e);

    if (e.size > left) {
      image::VolumeEntry unread = e;
      unread.unreadable = "not read, the files have far more data than the "
                          "image";
      return lister.entry(unread);
    }

    left -= e.size;
    return lister.entry(e);
  }

  Lister lister;

private:
  uint64_t left;
};

// "rsrc": the real resource fork. A file without one is an error.
class ForkPrinter : public image::VolumeVisitor {
public:
  ForkPrinter(Context &context, const image::Volume &volume)
      : finder(context, volume), missing(false), hashed(false) {}

  Action entry(const image::VolumeEntry &e) override {
    if (normalizePath(e.path) == finder.wanted && e.rsrcSize == 0) {
      missing = true;
      return STOP;
    }

    // A fork without a data stream is in the file system tree.
    hashed = e.rsrcHashes.present() || !e.rsrcData.empty();
    return finder.entry(e);
  }

  Finder finder;
  bool missing;
  // On a sealed volume: whether hashes cover the bytes of the fork.
  bool hashed;
};

Status listStatus(Context &context, const Lister &lister) {
  if (lister.writeFailed) {
    context.error = "cannot write the output";
    return FAILED;
  }

  return lister.failed ? PARTIAL : OK;
}

Status runOnVolume(Context &context, apfs::ApfsVolume &volume,
                   uint64_t containerBytes, ApfsCommand command) {
  if (command == APFS_LIST && context.request.hash) {
    HashLister hashes(context, volume, containerBytes);

    if (!volume.walk(hashes, context.error))
      return FAILED;

    return listStatus(context, hashes.lister);
  }

  if (command == APFS_LIST) {
    Lister lister(context, volume);

    if (!volume.walk(lister, context.error))
      return FAILED;

    return listStatus(context, lister);
  }

  if (command == APFS_CAT) {
    Catter catter(context, volume);

    if (!volume.walk(catter, context.error) || catter.failed)
      return FAILED;

    if (!catter.found) {
      context.error = "no such entry: " + context.request.path;
      return FAILED;
    }

    return OK;
  }

  if (command == APFS_RSRC) {
    ForkPrinter printer(context, volume);

    if (!volume.walk(printer, context.error) || printer.finder.failed)
      return FAILED;

    if (printer.missing) {
      context.error = "'" + context.request.path + "' has no resource fork";
      return FAILED;
    }

    if (!printer.finder.found) {
      context.error = "no such file";
      return FAILED;
    }

    if (volume.seal().sealed && context.request.verify) {
      if (printer.hashed)
        context.output.checked("the hashes of the resource fork");
      else
        context.output.notChecked("the resource fork, which has compressed "
                                  "data; the hashes are those of the content");
    }

    return OK;
  }

  ExtractSession session(context);

  if (!session.open())
    return FAILED;

  Extracter extracter(volume, session.extractor(),
                      decoderThreads(context.request.jobs));
  std::string walkError;
  const bool walked = volume.walk(extracter, walkError);
  extracter.finish();

  if (!walked || extracter.failed) {
    context.unsupportedCompression = extracter.unsupported;
    context.error = extracter.failed ? extracter.error : walkError;
    return FAILED;
  }

  return session.finish();
}

void noteChecks(Context &context, const apfs::Seal &seal, ApfsCommand command) {
  const bool reads = command == APFS_CAT || command == APFS_EXTRACT ||
                     (command == APFS_LIST && context.request.hash);

  if (!seal.sealed) {
    context.output.checked("the checksums of the APFS structures");
    context.output.notChecked("the file data, which has no checksum");
    return;
  }

  context.output.checked("the hashes of the file system tree");

  if (!context.request.verify)
    context.output.notChecked("the hashes of the file data (--no-verify)");
  else if (reads)
    context.output.checked("the hashes of the file data that was read");

  context.output.notChecked("the signature of the root hash");
}

std::string sealText(const apfs::Seal &seal) {
  if (!seal.sealed)
    return "not sealed";

  if (!seal.broken)
    return "sealed (the signature of the root hash is not checked)";

  return "broken seal, changed by transaction " +
         std::to_string(seal.brokenTransaction) +
         " (the signature of the root hash is not checked)";
}

// The whole file is the one partition of a raw container.
std::vector<image::Partition> wholeSource(const archive::Source &source) {
  image::Partition p;
  p.scheme = "none";
  p.size = source.size();
  return std::vector<image::Partition>(1, p);
}

class ApfsHandler : public Handler {
public:
  detect::Format format() const override { return detect::APFS; }

  Status info(Context &context) override;
  Status list(Context &context) override { return run(context, APFS_LIST); }
  Status cat(Context &context) override;
  Status rsrc(Context &context) override;
  Status extract(Context &context) override {
    return run(context, APFS_EXTRACT);
  }

private:
  static Status run(Context &context, ApfsCommand command);
};

Status ApfsHandler::info(Context &context) {
  context.output.print("format: APFS container\n");
  const Status status =
      describeApfs(context, *context.source,
                   wholeSource(*context.source), /*labels=*/false);

  if (status == OK)
    context.output.checked("the checksums of the container superblock, the "
                           "object map and the volume superblocks");

  return status;
}

Status ApfsHandler::cat(Context &context) {
  if (!context.request.hasPath) {
    context.error = "APFS containers need a path (see 'ls')";
    return FAILED;
  }

  return run(context, APFS_CAT);
}

Status ApfsHandler::rsrc(Context &context) {
  if (!context.request.hasPath) {
    context.error = "rsrc needs the path of a file";
    return FAILED;
  }

  return run(context, APFS_RSRC);
}

Status ApfsHandler::run(Context &context, ApfsCommand command) {
  const std::vector<image::Partition> partitions = wholeSource(*context.source);

  // Only with --format apfs.
  if (!hasApfs(*context.source, partitions)) {
    context.error = "there is no APFS container";
    return FAILED;
  }

  return runApfs(context, *context.source, partitions, command);
}

} // unnamed namespace

std::unique_ptr<Handler> createApfsHandler() {
  return std::unique_ptr<Handler>(new ApfsHandler());
}

bool hasApfs(const archive::Source &disk,
             const std::vector<image::Partition> &partitions) {
  for (const image::Partition &p : partitions) {
    if (holdsApfs(disk, p))
      return true;
  }

  return false;
}

Status describeApfs(Context &context, const archive::Source &disk,
                    const std::vector<image::Partition> &partitions,
                    bool labels) {
  const std::vector<Found> found = openContainers(disk, partitions);
  const std::vector<Candidate> volumes = listVolumes(found);
  io::Output &out = context.output;
  Status status = OK;

  for (const Found &f : found) {
    const std::string label =
        labels ? "partition " + std::to_string(f.partition) + ": " : "";

    if (f.result != apfs::OPENED) {
      out.print("%sAPFS container that cannot be read: %s\n", label.c_str(),
                f.error.c_str());

      if (status == OK) {
        status = statusOf(f.result);
        context.error = f.error;
      }

      continue;
    }

    const apfs::Container &c = *f.container;
    out.print("%sAPFS container, blocks of %u bytes, %llu blocks, "
              "transaction %llu\n",
              label.c_str(), c.blockSize(), big(c.blockCount()),
              big(c.transaction()));

    if (!c.notice().empty())
      out.print("%scheckpoint: %s\n", label.c_str(), c.notice().c_str());
  }

  for (size_t i = 0; i < volumes.size(); i++) {
    const apfs::VolumeInfo &info = *volumes[i].info;
    const std::string role = apfs::volumeRoleName(info.role);
    std::string text =
        "volume " + std::to_string(i) + ": " + quoted(info.name) + ", role " +
        (role.empty() ? "none" : role) + ", " +
        (info.caseSensitive ? "case-sensitive" : "case-insensitive") + ", " +
        (info.encrypted ? "encrypted" : "not encrypted") + ", ";
    std::string reason = info.unsupported;

    if (reason.empty()) {
      apfs::FileSystem files;
      const apfs::Result result =
          files.open(*found[volumes[i].found].container, info, reason);

      if (result == apfs::OPENED) {
        reason.clear();
        text += sealText(files.seal());
      } else if (result == apfs::DAMAGED && status == OK) {
        status = FAILED;
        context.error = "volume " + quoted(info.name) + ": " + reason;
      }
    }

    if (!reason.empty())
      text += std::string(info.sealed ? "sealed" : "not sealed") +
              "; cannot be read: " + reason;

    out.print("%s\n", text.c_str());
  }

  for (const Candidate &volume : volumes) {
    if (volume.info->sealed) {
      out.notChecked("the signature of the root hash of a sealed APFS volume");
      break;
    }
  }

  return status;
}

Status runApfs(Context &context, const archive::Source &disk,
               const std::vector<image::Partition> &partitions,
               ApfsCommand command) {
  const std::vector<Found> found = openContainers(disk, partitions);
  const std::vector<Candidate> volumes = listVolumes(found);

  // Without a volume that can be read, the error says what is wrong.
  for (const Found &f : found) {
    if (f.result != apfs::OPENED && !volumes.empty())
      context.output.printError(
          "warning: the APFS container in partition %llu cannot be read: %s\n",
          big(f.partition), f.error.c_str());
  }

  size_t index = 0;
  const Status chosen = choose(context, found, volumes, index);

  if (chosen != OK)
    return chosen;

  const apfs::VolumeInfo &info = *volumes[index].info;
  apfs::Container &container = *found[volumes[index].found].container;
  apfs::ApfsVolume volume;
  const apfs::Result opened = volume.open(container, info, context.error);

  if (opened != apfs::OPENED) {
    context.error = "volume " + quoted(info.name) + ": " + context.error;
    return statusOf(opened);
  }

  volume.setVerifyData(context.request.verify);

  if (!container.notice().empty())
    context.output.printError("warning: %s\n", container.notice().c_str());

  const apfs::Seal &seal = volume.seal();

  if (seal.broken)
    context.output.printError("warning: the seal of volume %s is broken\n",
                              quoted(info.name).c_str());

  if (command == APFS_LIST)
    context.output.printError(
        "volume %s (APFS%s%s), blocks of %u bytes\n",
        quoted(info.name).c_str(), info.caseSensitive ? ", case-sensitive" : "",
        seal.sealed ? ", sealed" : "", volume.blockSize());
  else if (volumes.size() > 1 && !context.request.hasVolume)
    context.output.printError("using volume %s; the others cannot be read\n",
                              quoted(info.name).c_str());

  const Status status = runOnVolume(
      context, volume, container.blockCount() * container.blockSize(), command);

  if (status == OK || status == PARTIAL)
    noteChecks(context, seal, command);

  return status;
}

} // namespace handler
