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
 *  exception for OpenSSL; see actool/COPYING.                         *
 ***********************************************************************/

#include "compile/context.h"

#include <algorithm>

#include "common/base/platform/platform.h"
#include "common/base/util/file.h"
#include "common/base/util/text.h"

namespace compile {

bool Context::hasDevice(const char *device) const {
  return std::find(options.devices.begin(), options.devices.end(), device) !=
         options.devices.end();
}

bool Context::readFile(const resources::CatalogSet &set,
                       const resources::CatalogEntry &entry,
                       util::Bytes &data) {
  const std::string path = util::joinPath(set.folder, entry.filename);
  // Before the file is read, which can be large.
  const size_t limit = std::min<size_t>(MaxFileSize, MaxTotalSize - bytesRead);
  platform::FileInfo info;
  if ((platform::getFileInfo(path, false, info) && info.size > limit) ||
      !util::readRegularFile(path, data, limit, false)) {
    fail(set, "The file \"" + util::escape(entry.filename) + "\" of \"" +
                  util::escape(set.name) +
                  "\" cannot be read or is too large.");
    return false;
  }
  bytesRead += data.size();
  return true;
}

bool Context::countPixels(const resources::CatalogSet &set,
                          const resources::CatalogEntry &entry, uint32_t width,
                          uint32_t height) {
  const bool exceeded = pixelsDecoded > MaxTotalPixels;
  pixelsDecoded += uint64_t(width) * height;
  if (pixelsDecoded <= MaxTotalPixels)
    return true;
  if (!exceeded)
    fail(set, "The file \"" + util::escape(entry.filename) + "\" of \"" +
                  util::escape(set.name) + "\" has " + std::to_string(width) +
                  "x" + std::to_string(height) +
                  " pixels. With it the images are over " +
                  std::to_string(MaxTotalPixels) +
                  " pixels, the limit of one run.");
  return false;
}

void Context::fail(const resources::CatalogSet &set, const std::string &text) {
  report.add({report::ERRORS, catalogs[set.catalog], getItem(set), text, "",
              ""});
}

std::string Context::getItem(const resources::CatalogSet &set,
                             const std::string &suffix) {
  return "./" + util::escape(set.path) + suffix;
}

void Context::warn(const resources::CatalogSet &set, const std::string &text,
                   const char *type, const std::string &suffix) {
  report.add({report::DOCUMENT_WARNINGS, catalogs[set.catalog],
              getItem(set, suffix), text, type, ""});
}

void Context::unsupported(const resources::CatalogSet &set,
                          const std::string &text) {
  const std::string &catalog = catalogs[set.catalog];
  if (options.skipUnsupported) {
    leaveOut(catalog, text);
  } else {
    report.add({report::ERRORS, catalog, getItem(set), text, "", ""});
  }
}

void Context::leaveOut(const std::string &catalog, const std::string &text) {
  if (report.notice(catalog, "Left out: " + text))
    ++omitted;
}

} // namespace compile
