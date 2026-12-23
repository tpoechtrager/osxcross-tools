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

#ifndef XC_UNPACK_HANDLER_VOLUME_VISITORS_H
#define XC_UNPACK_HANDLER_VOLUME_VISITORS_H

// The commands "ls", "cat", "x" and "rsrc" on a file system volume, as
// visitors of its walk. They use image::Volume only, so every handler of an
// image with a volume can use them.

#include <string>

#include "common/formats/extract/extractor.h"
#include "common/formats/image/volume.h"
#include "handler/handler.h"

namespace handler {

// "ls": one line for each entry, in the columns that the scripts of
// xc-sdk-gen parse (tests/scripts/compare-hfs.py).
class Lister : public image::VolumeVisitor {
public:
  Lister(Context &context, const image::Volume &volume)
      : context(context), volume(volume), failed(false), writeFailed(false) {}

  Action entry(const image::VolumeEntry &e) override;

  Context &context;
  const image::Volume &volume;
  // The content of some entry could not be read.
  bool failed;
  bool writeFailed;
};

// "cat <path>". 'failed' has the reason in context.error.
class Catter : public image::VolumeVisitor {
public:
  Catter(Context &context, const image::Volume &volume)
      : context(context), volume(volume), wanted(normalizePath(
                                              context.request.path)),
        found(false), failed(false) {}

  Action entry(const image::VolumeEntry &e) override;

  Context &context;
  const image::Volume &volume;
  std::string wanted;
  bool found;
  bool failed;
};

// "x": writes the entries. A hard link is a copy: every entry has the data.
class Extracter : public image::VolumeVisitor {
public:
  Extracter(const image::Volume &volume, unpack::Extractor &extractor)
      : volume(volume), extractor(extractor), failed(false),
        unsupported(false) {}

  Action entry(const image::VolumeEntry &e) override;

  const image::Volume &volume;
  unpack::Extractor &extractor;
  // 'error' has the reason; 'unsupported' is set for compressed data that
  // this build cannot read.
  bool failed;
  bool unsupported;
  std::string error;

private:
  Action stop();
  bool writeFile(const image::VolumeEntry &e, const unpack::Entry &x);
};

// "rsrc": the raw resource fork of the file.
class Finder : public image::VolumeVisitor {
public:
  Finder(Context &context, const image::Volume &volume)
      : context(context), volume(volume), wanted(normalizePath(
                                              context.request.path)),
        found(false), failed(false) {}

  Action entry(const image::VolumeEntry &e) override;

  Context &context;
  const image::Volume &volume;
  std::string wanted;
  bool found;
  bool failed;
};

} // namespace handler

#endif // XC_UNPACK_HANDLER_VOLUME_VISITORS_H
