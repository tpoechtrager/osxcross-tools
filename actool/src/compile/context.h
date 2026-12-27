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

#ifndef OSXCROSS_ACTOOL_COMPILE_CONTEXT_H
#define OSXCROSS_ACTOOL_COMPILE_CONTEXT_H

// What the parts of the compiler share.

#include <set>
#include <string>

#include "common/formats/image/car.h"
#include "common/formats/resources/asset-catalog.h"
#include "program/options.h"
#include "report/report.h"

namespace compile {

const size_t MaxFileSize = 256u << 20; // of one file of a set
const size_t MaxTotalSize = 1u << 30;  // of all files that are read
// Of all images that are decoded. The renditions stay in memory until
// Assets.car is written, and a small file can hold a very large image.
const uint64_t MaxTotalPixels = 512u << 20;

struct Context {
  Context(const program::Options &options, report::Report &report,
          const std::vector<std::string> &catalogs, image::CarProfile profile)
      : options(options), report(report), catalogs(catalogs),
        profile(profile) {}

  const program::Options &options;
  report::Report &report;
  const std::vector<std::string> &catalogs; // absolute paths
  image::CarProfile profile;
  size_t bytesRead = 0;
  uint64_t pixelsDecoded = 0;
  size_t omitted = 0; // what --skip-unsupported left out
  // The files next to Assets.car that the sets ask for.
  std::set<std::string> looseNames;

  // The file of an entry; says why not.
  bool readFile(const resources::CatalogSet &set,
                const resources::CatalogEntry &entry, util::Bytes &data);

  // Counts an image that is about to be decoded. Returns false if the run
  // would exceed MaxTotalPixels, with an error for the first such file.
  bool countPixels(const resources::CatalogSet &set,
                   const resources::CatalogEntry &entry, uint32_t width,
                   uint32_t height);

  // An error about a set.
  void fail(const resources::CatalogSet &set, const std::string &text);

  bool isMac() const { return profile == image::CAR_MACOS; }
  bool hasDevice(const char *device) const;

  // "./A.imageset" of a set, with 'suffix' after it.
  static std::string getItem(const resources::CatalogSet &set,
                             const std::string &suffix = std::string());

  // A warning about a set, printed with --warnings.
  void warn(const resources::CatalogSet &set, const std::string &text,
            const char *type, const std::string &suffix = std::string());

  // Content that is not handled. It is an error, or with --skip-unsupported a
  // notice, which is always printed; the caller leaves the content out. 'text'
  // names the set, the file or key and the value.
  void unsupported(const resources::CatalogSet &set, const std::string &text);

  // Names something that is left out.
  void leaveOut(const std::string &catalog, const std::string &text);
};

} // namespace compile

#endif // OSXCROSS_ACTOOL_COMPILE_CONTEXT_H
