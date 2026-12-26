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
 *  exception for OpenSSL; see notarytool/COPYING.                     *
 ***********************************************************************/

#include "program/submission-file.h"

#include <algorithm>
#include <cerrno>
#include <vector>

#include "common/base/macho/file.h"
#include "common/base/udif/trailer.h"
#include "common/base/util/bytes.h"

namespace program {

namespace {

// The record at the end of a ZIP archive, and the comment after it.
constexpr size_t ZipEndSize = 22;
constexpr size_t MaxZipComment = 0xffff;

bool startsWith(const util::Bytes &data, const std::string &magic) {
  return data.size() >= magic.size() &&
         std::equal(magic.begin(), magic.end(), data.begin());
}

bool hasZipEnd(const util::Bytes &tail) {
  const uint8_t magic[] = {'P', 'K', 5, 6};
  return std::search(tail.begin(), tail.end(), std::begin(magic),
                     std::end(magic)) != tail.end();
}

} // unnamed namespace

bool checkSubmissionFormat(const platform::FileReader &file,
                           std::string &error) {
  const uint64_t size = file.getSize();
  util::Bytes head(static_cast<size_t>(std::min<uint64_t>(size, 4096)));
  util::Bytes tail(static_cast<size_t>(
      std::min<uint64_t>(size, ZipEndSize + MaxZipComment)));
  size_t headCount, tailCount;

  if (!file.read(0, head.data(), head.size(), headCount) ||
      !file.read(size - tail.size(), tail.data(), tail.size(), tailCount) ||
      headCount != head.size() || tailCount != tail.size()) {
    error = "cannot read the file: " + platform::getErrorMessage(errno);
    return false;
  }

  if (startsWith(head, "PK\x03\x04")) {
    if (hasZipEnd(tail))
      return true;

    error = "the end of the ZIP archive is missing";
    return false;
  }

  if (startsWith(head, "xar!") ||
      (tail.size() >= udif::TrailerSize &&
       udif::hasMagic(&tail[tail.size() - udif::TrailerSize])))
    return true;

  error = "Apple's service takes only ZIP archives, disk images (.dmg) and "
          "signed installer packages (.pkg)";

  if (macho::isMachO(head))
    error += ". Put the program into a ZIP archive";

  return false;
}

} // namespace program
