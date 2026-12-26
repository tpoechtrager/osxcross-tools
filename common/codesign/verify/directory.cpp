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

#include "common/codesign/verify/directory.h"

#include <algorithm>

namespace verify {

const signature::CodeDirectory &getBestDirectory(
    const signature::EmbeddedSignature &embedded, util::Bytes *blob) {
  static const uint8_t Priorities[] = {
      signature::HashTypeSHA384, signature::HashTypeSHA256,
      signature::HashTypeSHA256Truncated, signature::HashTypeSHA1};
  const std::vector<signature::CodeDirectory> &directories =
      embedded.directories;
  size_t best = 0;

  for (uint8_t type : Priorities) {
    const auto found =
        std::find_if(directories.begin(), directories.end(),
                     [type](const signature::CodeDirectory &directory) {
                       return directory.hashType == type;
                     });

    if (found != directories.end()) {
      best = static_cast<size_t>(found - directories.begin());
      break;
    }
  }

  if (blob)
    *blob = embedded.directoryBlobs[best];

  return directories[best];
}

std::vector<size_t> getDirectoriesByHashType(
    const signature::EmbeddedSignature &embedded) {
  std::vector<size_t> indexes;

  for (size_t i = 0; i < embedded.directories.size(); ++i)
    indexes.push_back(i);

  std::stable_sort(indexes.begin(), indexes.end(),
                   [&embedded](size_t a, size_t b) {
                     return embedded.directories[a].hashType <
                            embedded.directories[b].hashType;
                   });
  return indexes;
}

} // namespace verify
