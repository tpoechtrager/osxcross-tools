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
 *  exception for OpenSSL; see common/COPYING.                         *
 ***********************************************************************/

#include "common/tests/harness/volume-lister.h"

#include <algorithm>
#include <cstdio>

#include "common/base/util/bytes.h"
#include "common/crypto/builtin/sha.h"
#include "common/formats/compress/lzfse.h"

namespace harness {

std::string hashContent(const image::Volume &volume,
                        const image::VolumeEntry &entry, size_t piece,
                        std::string &error) {
  crypto::builtin::Sha1 sha;
  std::vector<uint8_t> buffer(piece);

  for (uint64_t pos = 0; pos < entry.size;) {
    const size_t part =
        static_cast<size_t>(std::min<uint64_t>(piece, entry.size - pos));

    if (!volume.readFile(entry, pos, buffer.data(), part, error))
      return "ERROR";

    sha.update(buffer.data(), part);
    pos += part;
  }

  uint8_t digest[crypto::builtin::Sha1::DigestSize];
  sha.finish(digest);
  return util::toHex(digest, sizeof(digest));
}

std::string expectedListing(const std::vector<uint8_t> &expected) {
  const std::string text(expected.begin(), expected.end());

  if (compress::lzfseAvailable())
    return text;

  std::string result;
  size_t at = 0;

  while (at < text.size()) {
    size_t end = text.find('\n', at);
    end = end == std::string::npos ? text.size() : end + 1;
    std::string line = text.substr(at, end - at);

    if (line.compare(0, 9, "zip/lzfse") == 0)
      line = line.substr(0, line.rfind('\t', line.size() - 2) + 1) + "ERROR\n";

    result += line;
    at = end;
  }

  return result;
}

VolumeLister::Action VolumeLister::entry(const image::VolumeEntry &e) {
  static const char *const Types[] = {"file", "dir", "symlink", "other"};
  static const char *const Storage[] = {"plain", "decmpfs-attr",
                                        "decmpfs-rsrc", "unsupported"};
  std::string extra;
  std::string error;

  if (e.type == image::VolumeEntry::SYMLINK) {
    if (!volume.readLink(e, extra, error))
      extra = "ERROR";
  } else if (e.type == image::VolumeEntry::FILE) {
    extra = hashContent(volume, e, piece, error);
  }

  if (!error.empty())
    errors += e.path + ": " + error + "\n";

  char line[96];
  snprintf(line, sizeof(line), "\t%s\t%o\t%u\t%u\t%lld\t%llu\t%llu\t%s\t",
           Types[e.type], e.mode, e.uid, e.gid,
           static_cast<long long>(e.mtime),
           static_cast<unsigned long long>(e.size),
           static_cast<unsigned long long>(e.linkInode), Storage[e.storage]);
  text += e.path + line + extra + "\n";
  return CONTINUE;
}

} // namespace harness
