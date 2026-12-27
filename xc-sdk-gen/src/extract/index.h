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
 *  exception for OpenSSL; see xc-sdk-gen/COPYING.                     *
 ***********************************************************************/

#ifndef XC_SDK_GEN_EXTRACT_INDEX_H
#define XC_SDK_GEN_EXTRACT_INDEX_H

// The first pass over the Content of an .xip: all chunks are decoded and the
// cpio headers are read, the data is skipped. What it finds:
//
//  - the SDK directories, the symbolic links in the SDKs directories (the
//    versioned names) and which SDKs have libc++ headers of their own,
//    which decide the names and contents of the tarballs;
//  - the entries of the toolchain that go into the SDKs (the libc++ headers
//    and the manual pages, a few MB), which are kept in memory;
//  - for each chunk which SDK directories have entries in it, and where the
//    first header in it is, so that the second pass can decode only the
//    chunks that it needs and start reading in the middle of the stream.
//
// Only the directory of an SDK must come before what is in it, else the
// index fails. No other order of the entries is assumed (Xcode 16 and later
// sort them by base name, with the directories first; older ones have them
// in the order of the tree).

#include <cstdint>
#include <memory>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "common/formats/archive/chunks.h"
#include "common/formats/archive/cpio.h"
#include "common/formats/archive/pbzx.h"
#include "common/formats/archive/source.h"
#include "sdk/additions.h"

namespace extract {

const uint64_t NoHeader = UINT64_MAX;
// The number of SDK directories that an .xip may have (one bit each in the
// mask of a chunk).
const size_t MaxSdkDirectories = 64;
// The number of aliases (symbolic links in the SDKs directories) that an input
// may have, and of installer packages that a disk image may have.
const size_t MaxSdkLinks = 1024;
// The hard-linked files of an archive that are tracked, and the links without
// data of them that are wanted (see CpioLinks); each is a few words of memory.
const size_t MaxLinkGroups = 1u << 19;
const size_t MaxLinkedNames = 1u << 19;
const size_t MaxInstallerPackages = 64;
// The longest target of a symbolic link that is read (PATH_MAX of the
// systems that have 4096). The body of a link is held in memory, so a longer
// one is an error, not truncated.
const uint64_t MaxLinkTargetSize = 4096;
// The toolchain files that are kept in memory.
const uint64_t MaxToolchainBytes = 128u << 20;

struct SdkDirectory {
  SdkDirectory() : hasLibcxxVersion(false), bytes(0) {}

  std::string app;
  std::string platform; // "MacOSX"
  std::string name;     // "MacOSX.sdk"
  bool hasLibcxxVersion;
  uint64_t bytes; // the data of its files
};

struct SdkLink {
  std::string app;
  std::string platform;
  std::string name;
  std::string target;
};

struct ToolchainItem {
  std::string app;
  sdk::ToolchainEntry entry;
};

// A hard link of an SDK whose data is stored with another entry. In the
// cpio archive of an .xip every link of a file has the size of the file, but
// only the first of them (in the order of the archive) has the data; the
// others have placeholder bytes ("NULLcanary" and zeros), as cpio -i treats
// them, which makes a link of the first. The index records where the data
// is and where it must go.
struct LinkTarget {
  size_t directory; // the SDK directory
  std::string rest; // the path in it
};

// An installer package of an old image: a file Packages/MacOSX<version>.pkg,
// which gen_sdk_package.sh copies as it is.
struct PackageFile {
  PackageFile() : size(0) {}

  std::string name; // "MacOSX10.6.pkg"
  uint64_t size;
};

// A path of the toolchain that is kept for the SDKs: the libc++ directories
// and what is in them, and what is in the man directory. 'rest' is the path
// in the toolchain.
bool keptToolchainPath(const std::string &rest, bool isDirectory);

struct Index {
  Index() : toolchainBytes(0), sortedByName(true) {}

  std::vector<archive::PbzxChunk> chunks;
  // The chunks where an independent stream begins, if the chunks are not one
  // stream (the payloads of the packages of the Command Line Tools). Empty:
  // one stream. Runs of chunks do not cross the beginning of a stream.
  std::vector<size_t> streams;
  // What the SDKs are in, for the messages, if not an application ("the
  // Command Line Tools").
  std::string label;
  std::vector<uint64_t> firstHeader; // for each chunk, or NoHeader
  std::vector<uint64_t> masks;       // for each chunk, a bit for each directory
  std::vector<SdkDirectory> directories;
  std::vector<SdkLink> links;
  std::vector<std::string> apps; // the Xcode*.app directories
  std::vector<ToolchainItem> toolchain;
  // Of a disk image: the installer packages, which are the SDKs of an Xcode
  // that has no SDKs directory for macOS.
  std::vector<PackageFile> packages;
  uint64_t toolchainBytes;
  // True if all directories come first, and then the other entries sorted by
  // the bytes of their base names (Xcode 16 and later); else the entries are
  // in the order of a tree. For the messages only: nothing depends on it.
  bool sortedByName;
  // The links of SDK entries to the file that has the data, by the offset of
  // the header of the entry that has it; and the offsets of the headers of
  // those links. Such an entry is written when its first link is read.
  std::unordered_map<uint64_t, std::vector<LinkTarget> > linkTargets;
  std::unordered_set<uint64_t> linkMembers;
};

// Decodes all chunks with 'threads' threads and fills the index.
bool buildIndex(const archive::Source &content,
                const std::vector<archive::PbzxChunk> &chunks, unsigned threads,
                Index &index, archive::ChunkStats &stats, std::string &error);

// The handler of cpio entries that fills an index, for the streams that are
// not read by buildIndex() (the Apple Archive of an .aea file, see
// aea-index.h). 'index' must have its chunks, firstHeader and masks set; it
// and 'error' must outlive the builder. The entries come in the order of the
// stream, but runs of them may be left out.
class IndexBuilder {
public:
  IndexBuilder(Index &index, std::string &error);
  ~IndexBuilder();

  IndexBuilder(const IndexBuilder &) = delete;
  IndexBuilder &operator=(const IndexBuilder &) = delete;

  archive::CpioHandler &handler();
  bool hasFailed() const;

private:
  struct Impl;
  std::unique_ptr<Impl> impl;
};

} // namespace extract

#endif // XC_SDK_GEN_EXTRACT_INDEX_H
